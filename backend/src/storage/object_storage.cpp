/**
 * @file object_storage.cpp
 * @brief Implementation of photo object keys and of presigned URL generation.
 */
#include "storage/object_storage.h"

#include <algorithm>
#include <array>
#include <cctype>
#include <stdexcept>

#include <fmt/format.h>

#include "auth/password.h"
#include "storage/sigv4.h"

namespace divingmap {

namespace {

/**
 * @brief Number of hexadecimal digits in the random file name of a photo key.
 */
constexpr std::size_t random_name_length = 32;

/**
 * @brief Returns the file extension used in object keys for an image type.
 * @param type Image type.
 * @return The extension without the dot; an empty string for a value outside the enumeration.
 */
constexpr std::string_view extension_of(image_type type) {
    switch (type) {
        case image_type::jpeg:
            return "jpg";
        case image_type::png:
            return "png";
        case image_type::webp:
            return "webp";
    }
    return "";
}

/**
 * @brief Returns the storage for the process-wide object storage client.
 * @return Reference to the slot; empty until @ref init_object_storage has been called.
 */
std::optional<object_storage>& storage_slot() {
    static std::optional<object_storage> slot;
    return slot;
}

}  // namespace

/**
 * @brief Maps a MIME type such as "image/jpeg" to an @ref image_type.
 * @param mime MIME type; compared exactly.
 * @return The image type, or `std::nullopt` for an unsupported type.
 */
std::optional<image_type> image_type_from_mime(std::string_view mime) {
    if (mime == "image/jpeg") {
        return image_type::jpeg;
    }
    if (mime == "image/png") {
        return image_type::png;
    }
    if (mime == "image/webp") {
        return image_type::webp;
    }
    return std::nullopt;
}

/**
 * @brief Generates the object key for one upload of a user.
 * @param user_id Id of the uploading user.
 * @param type Image type; determines the extension.
 * @return A key of the form `photos/<user id>/<32 random hexadecimal digits>.<extension>`.
 * @throws std::runtime_error When random bytes cannot be generated.
 */
std::string new_photo_key(std::int64_t user_id, image_type type) {
    return fmt::format("photos/{}/{}.{}", user_id, random_hex(random_name_length / 2), extension_of(type));
}

/**
 * @brief Checks whether an object key has the format that @ref new_photo_key generates for this user.
 * @param key Object key to check.
 * @param user_id Id of the user who must own the key.
 * @return `true` when the key is `photos/<user_id>/` followed by 32 lowercase hexadecimal digits, a
 *         dot and a known extension.
 */
bool is_photo_key_of(std::string_view key, std::int64_t user_id) {
    const std::string prefix = fmt::format("photos/{}/", user_id);
    if (!key.starts_with(prefix)) {
        return false;
    }
    key.remove_prefix(prefix.size());

    const auto dot = key.find('.');
    if (dot != random_name_length) {
        return false;
    }
    const std::string_view name = key.substr(0, dot);
    const std::string_view extension = key.substr(dot + 1);

    const bool name_is_hex = std::ranges::all_of(
        name, [](unsigned char c) { return std::isdigit(c) != 0 || (c >= 'a' && c <= 'f'); });
    const bool known_extension =
        std::ranges::any_of(std::array{image_type::jpeg, image_type::png, image_type::webp},
                            [&](image_type type) { return extension == extension_of(type); });
    return name_is_hex && known_extension;
}

/**
 * @brief Creates a storage client and derives the host from the endpoint.
 * @param config Storage settings; the endpoint must contain `://`.
 */
object_storage::object_storage(storage_config config) : config_{std::move(config)} {
    const std::string_view endpoint = config_.endpoint;
    host_ = std::string{endpoint.substr(endpoint.find("://") + 3)};
}

/**
 * @brief Issues a presigned URL for uploading an object with HTTP PUT.
 * @param key Object key inside the bucket.
 * @param now Time of signing; the URL is valid for @ref upload_url_lifetime from then.
 * @return The complete URL.
 */
std::string object_storage::upload_url(std::string_view key, clock_type::time_point now) const {
    return _presign("PUT", key, upload_url_lifetime, now);
}

/**
 * @brief Issues a presigned URL for downloading an object with HTTP GET.
 * @param key Object key inside the bucket.
 * @param now Time of signing; the URL is valid for @ref download_url_lifetime from then.
 * @return The complete URL.
 */
std::string object_storage::download_url(std::string_view key, clock_type::time_point now) const {
    return _presign("GET", key, download_url_lifetime, now);
}

/**
 * @brief Builds a presigned path-style URL for one object.
 * @param method HTTP method the URL is valid for.
 * @param key Object key inside the bucket.
 * @param expires How long the URL stays valid.
 * @param now Time of signing; rounded down to whole seconds.
 * @return The URL `<endpoint>/<bucket>/<key>?<signed query>`, with the path URI-encoded.
 * @throws std::runtime_error When the signature computation fails.
 */
std::string object_storage::_presign(std::string_view method, std::string_view key, std::chrono::seconds expires,
                                   clock_type::time_point now) const {
    // Use "path-style" addresses: http://host/bucket/key. The local storage service has no per-bucket
    // domain names.
    const std::string path = fmt::format("/{}/{}", config_.bucket, key);

    const std::string query = sigv4::presigned_query(sigv4::presign_request{
        .method = method,
        .host = host_,
        .path = path,
        .region = config_.region,
        .access_key = config_.access_key,
        .secret_key = config_.secret_key,
        .expires = expires,
        .time = std::chrono::floor<std::chrono::seconds>(now),
    });

    return fmt::format("{}{}?{}", config_.endpoint, sigv4::uri_encode(path, false), query);
}

/**
 * @brief Installs the single process-wide object storage client, replacing any previous one.
 * @param storage Storage client to store.
 */
void init_object_storage(object_storage storage) {
    storage_slot().emplace(std::move(storage));
}

/**
 * @brief Returns the process-wide object storage client.
 * @return Reference to the client installed by @ref init_object_storage.
 * @throws std::logic_error When @ref init_object_storage has not been called. The check also runs in release
 *         builds, where an assert would be compiled out and the access would be undefined behaviour.
 */
const object_storage& get_object_storage() {
    const auto& slot = storage_slot();
    if (!slot.has_value()) {
        throw std::logic_error{"init_object_storage has not been called"};
    }
    return *slot;
}

}  // namespace divingmap
