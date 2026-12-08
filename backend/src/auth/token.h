/**
 * @file token.h
 * @brief Issuing and verifying login tokens.
 */
#ifndef DIVINGMAP_AUTH_TOKEN_H
#define DIVINGMAP_AUTH_TOKEN_H

#include <chrono>
#include <cstdint>
#include <string>

#include <tl/expected.hpp>

namespace divingmap {

/**
 * @brief Issues and verifies login tokens (JWT signed with HS256).
 */
class token_service {
  public:
    /// Clock used for the issue and expiry times of tokens.
    using clock_type = std::chrono::system_clock;

    /// Lifetime of a token when none is given to the constructor: seven days.
    static constexpr std::chrono::seconds default_lifetime = std::chrono::days{7};

    /**
     * @brief Creates a service that signs tokens with the given secret.
     * @param secret Secret key for the HS256 signature.
     * @param lifetime How long an issued token stays valid.
     */
    explicit token_service(std::string secret, std::chrono::seconds lifetime = default_lifetime);

    /**
     * @brief Issues a token for a user.
     * @param user_id Id of the user; stored in the `sub` claim.
     * @param now Time of issue. The token expires at this time, rounded down to whole seconds, plus the
     *        lifetime of the service.
     * @return The signed token.
     */
    [[nodiscard]] std::string issue(std::int64_t user_id, clock_type::time_point now = clock_type::now()) const;

    /**
     * @brief Verifies the signature and the validity period of a token.
     * @param token Token to verify.
     * @return The user id on success. An error description when the token is malformed, is not signed
     *         with HS256 and this secret, has a different issuer, has no expiry time or has expired, or
     *         its `sub` claim is not a positive integer.
     */
    [[nodiscard]] tl::expected<std::int64_t, std::string> verify(const std::string& token) const;

  private:
    std::string secret_;             ///< Secret key for the HS256 signature.
    std::chrono::seconds lifetime_;  ///< How long an issued token stays valid.
};

}  // namespace divingmap

#endif  // DIVINGMAP_AUTH_TOKEN_H
