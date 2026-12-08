/**
 * @file sigv4.cpp
 * @brief Implementation of AWS Signature Version 4 query string signing on top of OpenSSL.
 */
#include "storage/sigv4.h"

#include <array>
#include <cctype>
#include <iterator>
#include <span>
#include <stdexcept>

#include <fmt/chrono.h>
#include <fmt/format.h>
#include <openssl/evp.h>
#include <openssl/hmac.h>

#include "util/hex.h"

namespace divingmap::sigv4 {

namespace {

/**
 * @brief A SHA-256 digest; 32 bytes is the output length of SHA-256.
 */
using sha256_digest = std::array<unsigned char, 32>;

/**
 * @brief Views the characters of a string as unsigned bytes.
 *
 * The OpenSSL interfaces take `unsigned char*`, while strings hold `char`. Both are single-byte types
 * and the standard allows converting between them. The conversion is confined to this one function so
 * that `reinterpret_cast` does not appear anywhere else.
 *
 * @param text Text to view.
 * @return A span over the same memory as `text`.
 */
std::span<const unsigned char> as_bytes(std::string_view text) {
    return {reinterpret_cast<const unsigned char*>(text.data()), text.size()};
}

/**
 * @brief Computes the SHA-256 digest of data.
 * @param data Data to hash.
 * @return The digest.
 * @throws std::runtime_error When OpenSSL reports a failure.
 */
sha256_digest sha256(std::string_view data) {
    sha256_digest digest{};
    unsigned int length = 0;
    if (EVP_Digest(data.data(), data.size(), digest.data(), &length, EVP_sha256(), nullptr) != 1) {
        throw std::runtime_error{"SHA-256 计算失败"};
    }
    return digest;
}

/**
 * @brief Computes the HMAC-SHA256 of data.
 * @param key HMAC key.
 * @param data Data to authenticate.
 * @return The message authentication code.
 * @throws std::runtime_error When OpenSSL reports a failure.
 */
sha256_digest hmac_sha256(std::span<const unsigned char> key, std::string_view data) {
    sha256_digest digest{};
    unsigned int length = 0;
    if (HMAC(EVP_sha256(), key.data(), static_cast<int>(key.size()), as_bytes(data).data(), data.size(),
             digest.data(), &length) == nullptr) {
        throw std::runtime_error{"HMAC-SHA256 计算失败"};
    }
    return digest;
}

}  // namespace

/**
 * @brief URI-encodes text according to the SigV4 rules.
 * @param text Text to encode.
 * @param encode_slash When `false`, `/` is kept as it is.
 * @return The text with every byte other than `A-Z a-z 0-9 - _ . ~` (and `/` when it is kept)
 *         replaced by `%XX`.
 */
std::string uri_encode(std::string_view text, bool encode_slash) {
    std::string encoded;
    encoded.reserve(text.size());
    for (const char c : text) {
        const auto byte = static_cast<unsigned char>(c);
        const bool unreserved = std::isalnum(byte) != 0 || c == '-' || c == '_' || c == '.' || c == '~';
        if (unreserved || (c == '/' && !encode_slash)) {
            encoded.push_back(c);
        } else {
            fmt::format_to(std::back_inserter(encoded), "%{:02X}", byte);
        }
    }
    return encoded;
}

/**
 * @brief Computes the signed query string of a presigned URL.
 *
 * Only the `host` header is signed, the service is fixed to `s3`, and the payload is unsigned.
 *
 * @param request Inputs of the signature.
 * @return The signed query string, without the leading `?`.
 * @throws std::runtime_error When a SHA-256 or HMAC-SHA256 computation fails.
 */
std::string presigned_query(const presign_request& request) {
    const std::string date = fmt::format("{:%Y%m%d}", request.time);
    const std::string timestamp = fmt::format("{:%Y%m%dT%H%M%S}Z", request.time);
    const std::string scope = fmt::format("{}/{}/s3/aws4_request", date, request.region);

    // Query parameters must be sorted by name; the five names here are already in lexicographic order.
    const std::string query = fmt::format(
        "X-Amz-Algorithm=AWS4-HMAC-SHA256"
        "&X-Amz-Credential={}"
        "&X-Amz-Date={}"
        "&X-Amz-Expires={}"
        "&X-Amz-SignedHeaders=host",
        uri_encode(fmt::format("{}/{}", request.access_key, scope), true), timestamp, request.expires.count());

    // Step 1: the canonical request. A presigned URL does not know the request body, so the payload
    // is always written as UNSIGNED-PAYLOAD.
    const std::string canonical_request = fmt::format(
        "{}\n"         // method
        "{}\n"         // path
        "{}\n"         // query string
        "host:{}\n\n"  // signed headers, terminated by an empty line
        "host\n"       // list of signed header names
        "UNSIGNED-PAYLOAD",
        request.method, uri_encode(request.path, false), query, request.host);

    // Step 2: the string to sign.
    const std::string string_to_sign =
        fmt::format("AWS4-HMAC-SHA256\n{}\n{}\n{}", timestamp, scope, to_hex(sha256(canonical_request)));

    // Step 3: derive the signing key from the secret key layer by layer; each layer uses the result of
    // the previous one as the HMAC key.
    const std::string initial_key = fmt::format("AWS4{}", request.secret_key);
    const sha256_digest date_key = hmac_sha256(as_bytes(initial_key), date);
    const sha256_digest region_key = hmac_sha256(date_key, request.region);
    const sha256_digest service_key = hmac_sha256(region_key, "s3");
    const sha256_digest signing_key = hmac_sha256(service_key, "aws4_request");

    // Step 4: the signature.
    const sha256_digest signature = hmac_sha256(signing_key, string_to_sign);

    return fmt::format("{}&X-Amz-Signature={}", query, to_hex(signature));
}

}  // namespace divingmap::sigv4
