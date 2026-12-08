/**
 * @file token.cpp
 * @brief Implementation of the login token service on top of jwt-cpp.
 */
#include "auth/token.h"

#include <charconv>
#include <exception>
#include <system_error>

// jwt-cpp uses picojson by default; use jsoncpp instead, which the project already depends on.
#include <jwt-cpp/traits/open-source-parsers-jsoncpp/defaults.h>

namespace divingmap {

namespace {

/**
 * @brief Value of the `iss` claim written into issued tokens and required from verified ones.
 */
constexpr const char* issuer = "divingmap";

}  // namespace

/**
 * @brief Creates a service that signs tokens with the given secret.
 * @param secret Secret key for the HS256 signature.
 * @param lifetime How long an issued token stays valid.
 */
token_service::token_service(std::string secret, std::chrono::seconds lifetime)
    : secret_{std::move(secret)}, lifetime_{lifetime} {}

/**
 * @brief Issues a token for a user.
 * @param user_id Id of the user; stored in the `sub` claim as a decimal string.
 * @param now Time of issue; rounded down to whole seconds.
 * @return The signed token with the `iss`, `sub`, `iat` and `exp` claims set.
 */
std::string token_service::issue(std::int64_t user_id, clock_type::time_point now) const {
    // JWT timestamps have a resolution of one second.
    const auto issued_at = std::chrono::floor<std::chrono::seconds>(now);
    return jwt::create()
        .set_issuer(issuer)
        .set_subject(std::to_string(user_id))
        .set_issued_at(issued_at)
        .set_expires_at(issued_at + lifetime_)
        .sign(jwt::algorithm::hs256{secret_});
}

/**
 * @brief Verifies the signature and the validity period of a token.
 * @param token Token to verify.
 * @return The user id on success. An error description when the token is malformed, is not signed
 *         with HS256 and this secret, has a different issuer, has no expiry time or has expired, or
 *         its `sub` claim is not a positive integer.
 */
tl::expected<std::int64_t, std::string> token_service::verify(const std::string& token) const {
    try {
        const auto decoded = jwt::decode(token);

        std::error_code error;
        jwt::verify()
            // Accept HS256 only, so that an attacker cannot bypass the signature by switching the
            // algorithm to something like "none".
            .allow_algorithm(jwt::algorithm::hs256{secret_})
            .with_issuer(issuer)
            .verify(decoded, error);
        if (error) {
            return tl::unexpected(error.message());
        }
        if (!decoded.has_expires_at()) {
            return tl::unexpected(std::string{"令牌没有有效期"});
        }

        const std::string subject = decoded.get_subject();
        std::int64_t user_id{};
        const auto [end, ec] = std::from_chars(subject.data(), subject.data() + subject.size(), user_id);
        if (ec != std::errc{} || end != subject.data() + subject.size() || user_id <= 0) {
            return tl::unexpected(std::string{"令牌的 sub 不是合法的用户 id"});
        }
        return user_id;
    } catch (const std::exception& error) {
        // jwt::decode throws when the token is malformed.
        return tl::unexpected(std::string{error.what()});
    }
}

}  // namespace divingmap
