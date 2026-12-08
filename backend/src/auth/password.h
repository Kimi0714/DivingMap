/**
 * @file password.h
 * @brief Password hashing and verification with scrypt, and random hexadecimal strings.
 */
#ifndef DIVINGMAP_AUTH_PASSWORD_H
#define DIVINGMAP_AUTH_PASSWORD_H

#include <cstddef>
#include <string>
#include <string_view>

namespace divingmap {

/**
 * @brief Computes the scrypt hash of a password.
 *
 * The result is a self-describing string:
 * @code
 *     scrypt$<N>$<r>$<p>$<salt in hexadecimal>$<hash in hexadecimal>
 * @endcode
 * The parameters are stored together with the hash, so old passwords can still be verified after the
 * cost is raised later.
 *
 * @param password Password in plain text.
 * @return The self-describing hash string, computed with a fresh random salt.
 * @throws std::runtime_error When random bytes cannot be generated or the scrypt computation fails.
 * @warning This function is slow by design (about 0.1 second). Do not call it directly on an event
 *          loop thread.
 */
std::string hash_password(std::string_view password);

/**
 * @brief Verifies a password against a stored hash.
 * @param stored Hash string in the format produced by @ref hash_password.
 * @param password Password in plain text to check.
 * @return `true` when the password matches. `false` when it does not match, when `stored` is not in
 *         the expected format, or when the scrypt computation fails.
 * @warning As slow as @ref hash_password; do not call it directly on an event loop thread.
 */
bool verify_password(std::string_view stored, std::string_view password);

/**
 * @brief Generates random bytes and encodes them in hexadecimal.
 * @param bytes Number of random bytes to generate.
 * @return A lowercase hexadecimal string of `2 * bytes` characters.
 * @throws std::runtime_error When random bytes cannot be generated.
 */
std::string random_hex(std::size_t bytes);

}  // namespace divingmap

#endif  // DIVINGMAP_AUTH_PASSWORD_H
