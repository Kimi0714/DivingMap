/**
 * @file object_storage.h
 * @brief Photo object keys and presigned URLs for the S3-compatible object storage.
 */
#ifndef DIVINGMAP_STORAGE_OBJECT_STORAGE_H
#define DIVINGMAP_STORAGE_OBJECT_STORAGE_H

#include <chrono>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>

#include "config.h"

namespace divingmap {

/**
 * @brief Image types that may be uploaded.
 *
 * - `jpeg`: MIME type `image/jpeg`, extension `jpg`.
 * - `png`: MIME type `image/png`, extension `png`.
 * - `webp`: MIME type `image/webp`, extension `webp`.
 */
enum class image_type { jpeg, png, webp };

/**
 * @brief Maps a MIME type such as "image/jpeg" to an @ref image_type.
 * @param mime MIME type; compared exactly.
 * @return The image type, or `std::nullopt` for an unsupported type.
 */
std::optional<image_type> image_type_from_mime(std::string_view mime);

/**
 * @brief Generates the object key for one upload of a user.
 *
 * The key has the form `photos/<user id>/<32 random hexadecimal digits>.<extension>`.
 *
 * @param user_id Id of the uploading user.
 * @param type Image type; determines the extension.
 * @return A new random object key.
 * @throws std::runtime_error When random bytes cannot be generated.
 */
std::string new_photo_key(std::int64_t user_id, image_type type);

/**
 * @brief Checks whether an object key has the format that @ref new_photo_key generates for this user.
 *
 * Used when a trip post is published, to guarantee that a user can only reference photos they
 * uploaded themselves.
 *
 * @param key Object key to check.
 * @param user_id Id of the user who must own the key.
 * @return `true` when the key is `photos/<user_id>/` followed by 32 lowercase hexadecimal digits, a
 *         dot and a known extension.
 */
bool is_photo_key_of(std::string_view key, std::int64_t user_id);

/**
 * @brief Issues presigned URLs for the S3-compatible object storage.
 *
 * The backend never handles file contents itself: the browser takes the URL and uploads to or
 * downloads from the storage directly.
 */
class object_storage {
  public:
    /// Clock used for the signing time of URLs.
    using clock_type = std::chrono::system_clock;

    /// How long an upload URL stays valid: ten minutes.
    static constexpr std::chrono::seconds upload_url_lifetime = std::chrono::minutes{10};
    /// How long a download URL stays valid: one hour.
    static constexpr std::chrono::seconds download_url_lifetime = std::chrono::hours{1};

    /**
     * @brief Creates a storage client for the given configuration.
     * @param config Storage settings. The endpoint must have the form `http(s)://host[:port]`, as
     *        guaranteed by @ref load_config.
     */
    explicit object_storage(storage_config config);

    /**
     * @brief Issues a presigned URL for uploading an object with HTTP PUT.
     * @param key Object key inside the bucket.
     * @param now Time of signing; the URL is valid for @ref upload_url_lifetime from then.
     * @return The complete URL.
     * @throws std::runtime_error When the signature computation fails.
     */
    [[nodiscard]] std::string upload_url(std::string_view key, clock_type::time_point now = clock_type::now()) const;

    /**
     * @brief Issues a presigned URL for downloading an object with HTTP GET.
     * @param key Object key inside the bucket.
     * @param now Time of signing; the URL is valid for @ref download_url_lifetime from then.
     * @return The complete URL.
     * @throws std::runtime_error When the signature computation fails.
     */
    [[nodiscard]] std::string download_url(std::string_view key, clock_type::time_point now = clock_type::now()) const;

  private:
    /**
     * @brief Builds a presigned path-style URL for one object.
     * @param method HTTP method the URL is valid for.
     * @param key Object key inside the bucket.
     * @param expires How long the URL stays valid.
     * @param now Time of signing; rounded down to whole seconds.
     * @return The complete URL.
     * @throws std::runtime_error When the signature computation fails.
     */
    [[nodiscard]] std::string _presign(std::string_view method, std::string_view key, std::chrono::seconds expires,
                                      clock_type::time_point now) const;

    storage_config config_;  ///< Storage settings.
    std::string host_;       ///< The endpoint with the leading `http(s)://` removed.
};

/**
 * @brief Installs the single process-wide @ref object_storage.
 *
 * Called once in `main` before the server starts.
 *
 * @param storage Storage client to store.
 */
void init_object_storage(object_storage storage);

/**
 * @brief Returns the process-wide @ref object_storage.
 * @return Reference to the client installed by @ref init_object_storage.
 * @note @ref init_object_storage must have been called first; this is checked with an assertion only.
 */
const object_storage& get_object_storage();

}  // namespace divingmap

#endif  // DIVINGMAP_STORAGE_OBJECT_STORAGE_H
