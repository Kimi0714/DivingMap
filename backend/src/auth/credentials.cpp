/**
 * @file credentials.cpp
 * @brief Implementation of the registration and login request validation.
 */
#include "auth/credentials.h"

#include <algorithm>
#include <cctype>

#include <fmt/format.h>

#include "util/text.h"

namespace divingmap {

namespace {

/**
 * @brief Maximum length of an e-mail address, in bytes.
 */
constexpr std::size_t max_email_length = 254;

/**
 * @brief Checks that a string has the basic shape of an e-mail address.
 *
 * Only the most basic shape is checked: exactly one `@`, a non-empty local part, a domain of at least
 * three characters that contains a dot but neither starts nor ends with one, no whitespace, and a total
 * length of at most @ref max_email_length. Whether the address really exists can only be verified by
 * sending a confirmation e-mail.
 *
 * @param email Address to check.
 * @return `true` when the address passes the shape check.
 */
bool looks_like_email(std::string_view email) {
    const auto at = email.find('@');
    if (at == std::string_view::npos || email.find('@', at + 1) != std::string_view::npos) {
        return false;
    }
    const std::string_view local = email.substr(0, at);
    const std::string_view domain = email.substr(at + 1);
    const bool has_space = std::ranges::any_of(email, [](unsigned char c) { return std::isspace(c) != 0; });
    return !local.empty() && domain.size() >= 3 && domain.find('.') != std::string_view::npos &&
           domain.front() != '.' && domain.back() != '.' && !has_space && email.size() <= max_email_length;
}

/**
 * @brief Reads a string field from a JSON object.
 * @param body JSON object to read from.
 * @param key Name of the field.
 * @return The field value on success. An error message when the field is absent or not a string.
 */
tl::expected<std::string, std::string> read_string(const Json::Value& body, const char* key) {
    if (!body[key].isString()) {
        return tl::unexpected(fmt::format("{} 必须是字符串", key));
    }
    return body[key].asString();
}

}  // namespace

/**
 * @brief Normalizes an e-mail address by trimming surrounding whitespace and converting it to lowercase.
 * @param email Address as entered by the user.
 * @return The normalized address.
 */
std::string normalize_email(std::string_view email) {
    std::string normalized{trim(email)};
    std::ranges::transform(normalized, normalized.begin(),
                           [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    return normalized;
}

/**
 * @brief Validates the request body of POST /api/auth/login.
 * @param body Parsed JSON request body.
 * @return The request with a normalized e-mail address on success. An error message when the body is
 *         not an object or `email` or `password` is not a string.
 */
tl::expected<login_request, std::string> parse_login(const Json::Value& body) {
    if (!body.isObject()) {
        return tl::unexpected(std::string{"请求体必须是 JSON 对象"});
    }
    const auto email = read_string(body, "email");
    if (!email) {
        return tl::unexpected(email.error());
    }
    const auto password = read_string(body, "password");
    if (!password) {
        return tl::unexpected(password.error());
    }
    return login_request{.email = normalize_email(*email), .password = *password};
}

/**
 * @brief Validates the request body of POST /api/auth/register.
 * @param body Parsed JSON request body.
 * @return The validated request on success, with the nickname defaulting to the part of the e-mail
 *         address before the `@`. An error message when any login check fails, the e-mail address is
 *         malformed, the password length is out of range, or the nickname is not a string or too long.
 */
tl::expected<registration_request, std::string> parse_registration(const Json::Value& body) {
    // The registration body is a superset of the login body, so reuse the login parser first and then
    // apply the stricter checks.
    return parse_login(body).and_then([&](login_request login) -> tl::expected<registration_request, std::string> {
        if (!looks_like_email(login.email)) {
            return tl::unexpected(std::string{"email 格式不正确"});
        }
        if (login.password.size() < min_password_length) {
            return tl::unexpected(fmt::format("密码至少 {} 位", min_password_length));
        }
        if (login.password.size() > max_password_length) {
            return tl::unexpected(fmt::format("密码不能超过 {} 位", max_password_length));
        }

        std::string nickname;
        if (const Json::Value& value = body["nickname"]; !value.isNull()) {
            if (!value.isString()) {
                return tl::unexpected(std::string{"nickname 必须是字符串"});
            }
            const std::string raw = value.asString();
            nickname = std::string{trim(raw)};
        }
        if (nickname.empty()) {
            nickname = login.email.substr(0, login.email.find('@'));
        }
        if (count_code_points(nickname) > max_nickname_length) {
            return tl::unexpected(fmt::format("昵称不能超过 {} 个字符", max_nickname_length));
        }

        return registration_request{
            .email = std::move(login.email),
            .password = std::move(login.password),
            .nickname = std::move(nickname),
        };
    });
}

}  // namespace divingmap
