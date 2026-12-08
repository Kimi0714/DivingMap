/**
 * @file auth_test.cpp
 * @brief Unit tests for authentication: password hashing, JWT issuing and verification, bearer token extraction,
 *        and parsing of registration and login requests.
 */
#include <chrono>
#include <string>

#include <catch2/catch_test_macros.hpp>

#include "auth/credentials.h"
#include "auth/current_user.h"
#include "auth/password.h"
#include "auth/token.h"

using namespace std::chrono_literals;
using divingmap::token_service;

namespace {

/** @brief Signing secret used by the token tests; long enough to be accepted by token_service. */
const std::string test_secret = "unit-test-secret-0123456789abcdef";

/**
 * @brief Builds a valid registration request body.
 *
 * The e-mail deliberately has surrounding whitespace and mixed case so that tests can observe normalization.
 *
 * @return JSON object with the fields "email" and "password" and no "nickname".
 */
Json::Value registration_body() {
    Json::Value body;
    body["email"] = "  Diver@Example.COM ";
    body["password"] = "correct horse";
    return body;
}

}  // namespace

TEST_CASE("密码哈希可以验证，且每次的盐不同") {
    const std::string first = divingmap::hash_password("correct horse");
    const std::string second = divingmap::hash_password("correct horse");

    CHECK(first.starts_with("scrypt$"));
    CHECK(first != second);
    CHECK(divingmap::verify_password(first, "correct horse"));
    CHECK(divingmap::verify_password(second, "correct horse"));
    CHECK_FALSE(divingmap::verify_password(first, "correct horsf"));
    CHECK_FALSE(divingmap::verify_password(first, ""));
}

TEST_CASE("格式不对的哈希一律验证失败") {
    for (const char* stored : {"", "plaintext", "scrypt$1$2$3", "bcrypt$16$8$1$00$00", "scrypt$x$8$1$00$00",
                               "scrypt$16$8$1$zz$00", "scrypt$16$8$1$00$", "scrypt$15$8$1$00$00"}) {
        INFO("stored: " << stored);
        CHECK_FALSE(divingmap::verify_password(stored, "anything"));
    }
}

TEST_CASE("random_hex 生成指定长度的十六进制串") {
    const std::string a = divingmap::random_hex(32);
    const std::string b = divingmap::random_hex(32);

    CHECK(a.size() == 64);
    CHECK(a.find_first_not_of("0123456789abcdef") == std::string::npos);
    CHECK(a != b);
}

TEST_CASE("令牌签发后可以验证出用户 id") {
    const token_service tokens{test_secret};

    const auto user_id = tokens.verify(tokens.issue(42));

    REQUIRE(user_id.has_value());
    CHECK(*user_id == 42);
}

TEST_CASE("拒绝过期的令牌") {
    const token_service tokens{test_secret, 1h};

    const std::string expired = tokens.issue(42, token_service::clock_type::now() - 2h);

    CHECK_FALSE(tokens.verify(expired).has_value());
}

TEST_CASE("拒绝用别的密钥签发的令牌") {
    const token_service ours{test_secret};
    const token_service theirs{"another-secret-0123456789abcdefgh"};

    CHECK_FALSE(ours.verify(theirs.issue(42)).has_value());
}

TEST_CASE("拒绝被篡改或格式错误的令牌") {
    const token_service tokens{test_secret};
    std::string token = tokens.issue(42);

    // Changing one character of the payload part (after the first dot) makes the signature stop matching.
    const auto payload_start = token.find('.') + 1;
    token[payload_start + 3] = token[payload_start + 3] == 'A' ? 'B' : 'A';
    CHECK_FALSE(tokens.verify(token).has_value());

    CHECK_FALSE(tokens.verify("").has_value());
    CHECK_FALSE(tokens.verify("not-a-jwt").has_value());
    CHECK_FALSE(tokens.verify("a.b.c").has_value());
}

TEST_CASE("拒绝 alg 为 none 的令牌") {
    const token_service tokens{test_secret};
    // Header {"alg":"none","typ":"JWT"}, payload {"iss":"divingmap","sub":"1","exp":9999999999}, no signature.
    const std::string unsigned_token =
        "eyJhbGciOiJub25lIiwidHlwIjoiSldUIn0."
        "eyJpc3MiOiJkaXZpbmdtYXAiLCJzdWIiOiIxIiwiZXhwIjo5OTk5OTk5OTk5fQ.";

    CHECK_FALSE(tokens.verify(unsigned_token).has_value());
}

TEST_CASE("从 Authorization 头里取出令牌") {
    CHECK(divingmap::bearer_token("Bearer abc.def.ghi") == "abc.def.ghi");
    CHECK(divingmap::bearer_token("Bearer   abc  ") == "abc");
    CHECK_FALSE(divingmap::bearer_token("").has_value());
    CHECK_FALSE(divingmap::bearer_token("Bearer ").has_value());
    CHECK_FALSE(divingmap::bearer_token("Basic dXNlcjpwYXNz").has_value());
    CHECK_FALSE(divingmap::bearer_token("abc.def.ghi").has_value());
}

TEST_CASE("注册时邮箱被规范化，昵称默认取邮箱前缀") {
    const auto registration = divingmap::parse_registration(registration_body());

    REQUIRE(registration.has_value());
    CHECK(registration->email == "diver@example.com");
    CHECK(registration->password == "correct horse");
    CHECK(registration->nickname == "diver");
}

TEST_CASE("注册时可以指定昵称") {
    Json::Value body = registration_body();
    body["nickname"] = "  潜水员小王 ";

    CHECK(divingmap::parse_registration(body)->nickname == "潜水员小王");
}

TEST_CASE("拒绝不合法的注册信息") {
    Json::Value body = registration_body();
    body["password"] = "short";
    CHECK_FALSE(divingmap::parse_registration(body).has_value());

    body = registration_body();
    body["password"] = std::string(divingmap::max_password_length + 1, 'x');
    CHECK_FALSE(divingmap::parse_registration(body).has_value());

    for (const char* email : {"", "no-at-sign", "@example.com", "a@", "a@b", "a@@example.com", "a b@example.com",
                              "a@.com", "a@example."}) {
        INFO("email: " << email);
        body = registration_body();
        body["email"] = email;
        CHECK_FALSE(divingmap::parse_registration(body).has_value());
    }

    body = registration_body();
    body.removeMember("password");
    CHECK_FALSE(divingmap::parse_registration(body).has_value());

    body = registration_body();
    body["nickname"] = std::string(divingmap::max_nickname_length + 1, 'x');
    CHECK_FALSE(divingmap::parse_registration(body).has_value());
}

TEST_CASE("登录只要求字段存在，不校验密码强度") {
    Json::Value body;
    body["email"] = "Diver@Example.com";
    body["password"] = "x";

    const auto login = divingmap::parse_login(body);

    REQUIRE(login.has_value());
    CHECK(login->email == "diver@example.com");
    CHECK(login->password == "x");

    body["password"] = 123;
    CHECK_FALSE(divingmap::parse_login(body).has_value());
}
