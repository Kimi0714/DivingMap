/**
 * @file config_test.cpp
 * @brief Unit tests for load_config: defaults, overrides from environment variables and validation errors.
 */
#include <map>
#include <optional>
#include <string>
#include <string_view>

#include <catch2/catch_test_macros.hpp>

#include "config.h"

namespace {

/**
 * @brief Builds a fake environment lookup for load_config from a fixed set of variables.
 * @param values Environment variables to expose, name to value.
 * @return Callable that takes a variable name and returns its value, or std::nullopt if it is not in @p values.
 */
auto env_from(std::map<std::string, std::string, std::less<>> values) {
    return [values = std::move(values)](std::string_view key) -> std::optional<std::string> {
        const auto it = values.find(key);
        return it == values.end() ? std::nullopt : std::optional{it->second};
    };
}

}  // namespace

TEST_CASE("没有环境变量时使用默认值") {
    const auto config = divingmap::load_config(env_from({}));

    REQUIRE(config.has_value());
    CHECK(config->listen_port == 8080);
    CHECK(config->db.host == "127.0.0.1");
    CHECK(config->db.port == 5432);
}

TEST_CASE("环境变量覆盖默认值") {
    const auto config = divingmap::load_config(env_from({
        {"PORT", "9090"},
        {"DB_HOST", "db.internal"},
        {"DB_PORT", "6543"},
        {"DB_PASSWORD", "secret"},
    }));

    REQUIRE(config.has_value());
    CHECK(config->listen_port == 9090);
    CHECK(config->db.host == "db.internal");
    CHECK(config->db.port == 6543);
    CHECK(config->db.password == "secret");
    CHECK(config->db.user == "divingmap");
}

TEST_CASE("非法端口返回错误而不是抛异常") {
    for (const char* bad : {"abc", "80a", "0", "65536", "-1", ""}) {
        const auto config = divingmap::load_config(env_from({{"DB_PORT", bad}}));

        REQUIRE_FALSE(config.has_value());
        CHECK(config.error().find("DB_PORT") != std::string::npos);
    }
}

TEST_CASE("JWT_SECRET 可选，但设置时不能太短") {
    CHECK(divingmap::load_config(env_from({}))->jwt_secret == std::nullopt);

    const std::string secret(divingmap::min_jwt_secret_length, 's');
    CHECK(divingmap::load_config(env_from({{"JWT_SECRET", secret}}))->jwt_secret == secret);

    CHECK_FALSE(divingmap::load_config(env_from({{"JWT_SECRET", "too-short"}})).has_value());
}

TEST_CASE("S3_ENDPOINT 去掉末尾斜杠，且必须是不带路径的 http(s) 地址") {
    CHECK(divingmap::load_config(env_from({}))->storage.endpoint == "http://localhost:9000");
    CHECK(divingmap::load_config(env_from({{"S3_ENDPOINT", "https://s3.example.com/"}}))->storage.endpoint ==
          "https://s3.example.com");

    for (const char* bad : {"localhost:9000", "ftp://host", "http://", "http://host/path"}) {
        INFO("endpoint: " << bad);
        CHECK_FALSE(divingmap::load_config(env_from({{"S3_ENDPOINT", bad}})).has_value());
    }
}
