/**
 * @file credentials.h
 * @brief Validation of the request bodies of the registration and login endpoints.
 */
#ifndef DIVINGMAP_AUTH_CREDENTIALS_H
#define DIVINGMAP_AUTH_CREDENTIALS_H

#include <cstddef>
#include <string>
#include <string_view>

#include <json/json.h>
#include <tl/expected.hpp>

namespace divingmap {

/**
 * @brief Minimum password length accepted at registration, in bytes.
 */
inline constexpr std::size_t min_password_length = 8;

/**
 * @brief Maximum password length accepted at registration, in bytes.
 */
inline constexpr std::size_t max_password_length = 128;

/**
 * @brief Maximum nickname length, counted in Unicode code points.
 */
inline constexpr std::size_t max_nickname_length = 40;

/**
 * @brief Validated body of a registration request.
 */
struct registration_request {
    std::string email;     ///< Normalized e-mail address (trimmed, lowercase).
    std::string password;  ///< Password in plain text, exactly as sent.
    std::string nickname;  ///< Trimmed nickname; never empty.
};

/**
 * @brief Validated body of a login request.
 */
struct login_request {
    std::string email;     ///< Normalized e-mail address (trimmed, lowercase).
    std::string password;  ///< Password in plain text, exactly as sent.
};

/**
 * @brief Normalizes an e-mail address by trimming surrounding whitespace and converting it to lowercase.
 *
 * Normalizing guarantees that the same address can only be registered once.
 *
 * @param email Address as entered by the user.
 * @return The normalized address.
 */
std::string normalize_email(std::string_view email);

/**
 * @brief Validates the request body of POST /api/auth/register.
 *
 * When no nickname is given (absent, null, or empty after trimming), the part of the e-mail address
 * before the `@` is used.
 *
 * @param body Parsed JSON request body.
 * @return The validated request on success. An error message for the user when the body is not an
 *         object, `email` or `password` is not a string, the e-mail address is malformed, the password
 *         length is outside [@ref min_password_length, @ref max_password_length], `nickname` is not a
 *         string, or the nickname is longer than @ref max_nickname_length code points.
 */
tl::expected<registration_request, std::string> parse_registration(const Json::Value& body);

/**
 * @brief Validates the request body of POST /api/auth/login.
 *
 * Only the types of the fields are checked; the e-mail address is normalized but its format and the
 * password length are not checked.
 *
 * @param body Parsed JSON request body.
 * @return The validated request on success. An error message for the user when the body is not an
 *         object or `email` or `password` is not a string.
 */
tl::expected<login_request, std::string> parse_login(const Json::Value& body);

}  // namespace divingmap

#endif  // DIVINGMAP_AUTH_CREDENTIALS_H
