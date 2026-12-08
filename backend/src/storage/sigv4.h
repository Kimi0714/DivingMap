/**
 * @file sigv4.h
 * @brief AWS Signature Version 4 query string signing (presigned URLs).
 */
#ifndef DIVINGMAP_STORAGE_SIGV4_H
#define DIVINGMAP_STORAGE_SIGV4_H

#include <chrono>
#include <string>
#include <string_view>

namespace divingmap::sigv4 {

/**
 * @brief All inputs needed for the "query string signature" (presigned URL) of AWS Signature Version 4.
 *
 * @see https://docs.aws.amazon.com/AmazonS3/latest/API/sigv4-query-string-auth.html for the
 *      specification.
 */
struct presign_request {
    std::string_view method;  ///< HTTP method: "GET" or "PUT".
    /// Host, for example "localhost:9000". It is part of the signature, so it must be identical to the
    /// Host header of the actual request.
    std::string_view host;
    std::string_view path;         ///< Path starting with `/`, not URI-encoded yet.
    std::string_view region;       ///< Region name used in the credential scope.
    std::string_view access_key;   ///< Access key id.
    std::string_view secret_key;   ///< Secret access key.
    std::chrono::seconds expires;  ///< How long the URL stays valid, counted from `time`.
    std::chrono::sys_seconds time; ///< Time of signing (UTC).
};

/**
 * @brief URI-encodes text according to the SigV4 rules.
 *
 * Only `A-Z a-z 0-9 - _ . ~` are kept; every other byte is converted to `%XX` with uppercase
 * hexadecimal digits.
 *
 * @param text Text to encode.
 * @param encode_slash When `false`, the `/` characters of a path are kept as they are.
 * @return The encoded text.
 */
std::string uri_encode(std::string_view text, bool encode_slash);

/**
 * @brief Computes the signed query string of a presigned URL.
 *
 * The result has the form
 * @code
 *   X-Amz-Algorithm=...&X-Amz-Credential=...&...&X-Amz-Signature=...
 * @endcode
 *
 * @param request Inputs of the signature.
 * @return The signed query string, without the leading `?`.
 * @throws std::runtime_error When a SHA-256 or HMAC-SHA256 computation fails.
 */
std::string presigned_query(const presign_request& request);

}  // namespace divingmap::sigv4

#endif  // DIVINGMAP_STORAGE_SIGV4_H
