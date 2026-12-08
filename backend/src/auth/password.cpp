/**
 * @file password.cpp
 * @brief Implementation of scrypt password hashing on top of OpenSSL.
 */
#include "auth/password.h"

#include <charconv>
#include <cstdint>
#include <optional>
#include <ranges>
#include <span>
#include <stdexcept>
#include <vector>

#include <fmt/format.h>
#include <openssl/crypto.h>
#include <openssl/evp.h>
#include <openssl/rand.h>

#include "util/hex.h"

namespace divingmap {

namespace {

/**
 * @brief Owning buffer of raw bytes.
 */
using byte_buffer = std::vector<unsigned char>;

/**
 * @brief Cost parameters of scrypt.
 */
struct scrypt_params {
    std::uint64_t n{};  ///< CPU/memory cost parameter N.
    std::uint64_t r{};  ///< Block size parameter r.
    std::uint64_t p{};  ///< Parallelization parameter p.
};

/**
 * @brief Parameters used for new hashes.
 *
 * One of the scrypt parameter sets recommended by OWASP; it uses about 64 MB of memory.
 */
constexpr scrypt_params default_params{.n = 1u << 16, .r = 8, .p = 2};

/**
 * @brief Length of the random salt of a new hash, in bytes.
 */
constexpr std::size_t salt_bytes = 16;

/**
 * @brief Length of a new hash, in bytes.
 */
constexpr std::size_t hash_bytes = 32;

/**
 * @brief Memory limit passed to OpenSSL for scrypt, in bytes.
 *
 * OpenSSL allows scrypt only 32 MB by default, which is not enough, so the limit is raised to 256 MB.
 */
constexpr std::uint64_t max_memory = 256u << 20;

/**
 * @brief Decodes a hexadecimal string into bytes.
 * @param hex Hexadecimal text with two digits per byte.
 * @return The decoded bytes on success. `std::nullopt` when the length is odd or a character is not a
 *         hexadecimal digit.
 */
std::optional<byte_buffer> from_hex(std::string_view hex) {
    if (hex.size() % 2 != 0) {
        return std::nullopt;
    }
    byte_buffer bytes(hex.size() / 2);
    for (std::size_t i = 0; i < bytes.size(); ++i) {
        const char* first = hex.data() + i * 2;
        const auto [end, ec] = std::from_chars(first, first + 2, bytes[i], 16);
        if (ec != std::errc{} || end != first + 2) {
            return std::nullopt;
        }
    }
    return bytes;
}

/**
 * @brief Parses an unsigned decimal integer.
 * @param text Text to parse; it must consist of the number only.
 * @return The value on success. `std::nullopt` when the text is not a number, has trailing characters,
 *         or does not fit in 64 bits.
 */
std::optional<std::uint64_t> parse_uint(std::string_view text) {
    std::uint64_t value{};
    const auto [end, ec] = std::from_chars(text.data(), text.data() + text.size(), value);
    if (ec != std::errc{} || end != text.data() + text.size()) {
        return std::nullopt;
    }
    return value;
}

/**
 * @brief Derives a key from a password with scrypt.
 * @param password Password in plain text.
 * @param salt Salt bytes.
 * @param params Cost parameters.
 * @param length Number of bytes to derive.
 * @return The derived bytes on success. `std::nullopt` when OpenSSL rejects the parameters or the
 *         computation would exceed @ref max_memory.
 */
std::optional<byte_buffer> scrypt(std::string_view password, std::span<const unsigned char> salt, scrypt_params params,
                            std::size_t length) {
    byte_buffer hash(length);
    const int ok = EVP_PBE_scrypt(password.data(), password.size(), salt.data(), salt.size(), params.n, params.r,
                                  params.p, max_memory, hash.data(), hash.size());
    if (ok != 1) {
        return std::nullopt;
    }
    return hash;
}

/**
 * @brief Generates cryptographically secure random bytes.
 * @param count Number of bytes to generate.
 * @return The random bytes.
 * @throws std::runtime_error When OpenSSL cannot generate random bytes.
 */
byte_buffer random_bytes(std::size_t count) {
    byte_buffer bytes(count);
    if (RAND_bytes(bytes.data(), static_cast<int>(bytes.size())) != 1) {
        throw std::runtime_error{"无法生成随机数"};
    }
    return bytes;
}

}  // namespace

/**
 * @brief Generates random bytes and encodes them in hexadecimal.
 * @param bytes Number of random bytes to generate.
 * @return A lowercase hexadecimal string of `2 * bytes` characters.
 * @throws std::runtime_error When random bytes cannot be generated.
 */
std::string random_hex(std::size_t bytes) {
    return to_hex(random_bytes(bytes));
}

/**
 * @brief Computes the scrypt hash of a password with a fresh random salt and @ref default_params.
 * @param password Password in plain text.
 * @return A string of the form `scrypt$<N>$<r>$<p>$<salt hex>$<hash hex>`.
 * @throws std::runtime_error When random bytes cannot be generated or the scrypt computation fails.
 */
std::string hash_password(std::string_view password) {
    const byte_buffer salt = random_bytes(salt_bytes);
    const auto hash = scrypt(password, salt, default_params, hash_bytes);
    if (!hash) {
        throw std::runtime_error{"scrypt 计算失败"};
    }
    return fmt::format("scrypt${}${}${}${}${}", default_params.n, default_params.r, default_params.p, to_hex(salt),
                       to_hex(*hash));
}

/**
 * @brief Verifies a password against a stored hash, using the parameters and salt stored in the hash.
 * @param stored Hash string in the format produced by @ref hash_password.
 * @param password Password in plain text to check.
 * @return `true` when the password matches. `false` when it does not match, when `stored` is not in
 *         the expected format, or when the scrypt computation fails.
 */
bool verify_password(std::string_view stored, std::string_view password) {
    std::vector<std::string_view> fields;
    for (const auto part : stored | std::views::split('$')) {
        fields.emplace_back(part.begin(), part.end());
    }
    // scrypt, N, r, p, salt, hash.
    constexpr std::size_t field_count = 6;
    if (fields.size() != field_count || fields[0] != "scrypt") {
        return false;
    }

    const auto n = parse_uint(fields[1]);
    const auto r = parse_uint(fields[2]);
    const auto p = parse_uint(fields[3]);
    const auto salt = from_hex(fields[4]);
    const auto expected = from_hex(fields[5]);
    if (!n || !r || !p || !salt || !expected || expected->empty()) {
        return false;
    }

    const auto actual = scrypt(password, *salt, scrypt_params{.n = *n, .r = *r, .p = *p}, expected->size());
    if (!actual) {
        return false;
    }
    // Compare in constant time, so that the response time does not reveal a prefix of the hash.
    return CRYPTO_memcmp(actual->data(), expected->data(), expected->size()) == 0;
}

}  // namespace divingmap
