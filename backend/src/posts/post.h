/**
 * @file post.h
 * @brief Trip post data types, request validation and JSON serialization.
 */
#ifndef DIVINGMAP_POSTS_POST_H
#define DIVINGMAP_POSTS_POST_H

#include <concepts>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include <json/json.h>
#include <tl/expected.hpp>

namespace divingmap {

/// @name Limits
/// @{

/// Maximum length of a post title, counted in Unicode code points.
inline constexpr std::size_t max_post_title_length = 100;
/// Maximum size of the post content, in bytes.
inline constexpr std::size_t max_post_content_bytes = 20'000;
/// Maximum number of photos attached to one post.
inline constexpr std::size_t max_photos_per_post = 9;
/// Largest accepted maximum depth, in meters; slightly above the world record for scuba diving.
inline constexpr double max_depth_meters = 350.0;
/// Largest accepted width or height of a photo, in pixels.
inline constexpr int max_image_dimension = 20'000;

/// @}

/**
 * @brief A photo attached to a trip post.
 */
struct post_photo {
    std::string key;            ///< Key of the photo in the object storage.
    std::optional<int> width;   ///< Width in pixels, if the client reported it.
    std::optional<int> height;  ///< Height in pixels, if the client reported it.

    /// Member-wise equality.
    friend bool operator==(const post_photo&, const post_photo&) = default;
};

/**
 * @brief A trip post, as read from the database.
 */
struct trip_post {
    std::int64_t id{};                     ///< Database id.
    std::int64_t site_id{};                ///< Id of the dive site the post is about.
    std::int64_t author_id{};              ///< Id of the user who wrote the post.
    std::string author_nickname;           ///< Nickname of the author.
    std::string title;                     ///< Title.
    std::string content;                   ///< Body text.
    std::optional<std::string> dive_date;  ///< Date of the dive, YYYY-MM-DD.
    std::optional<double> max_depth_m;     ///< Maximum depth of the dive, in meters.
    std::string visibility;                ///< "public" or "private".
    std::string created_at;                ///< Creation time, ISO 8601 in UTC.
    std::vector<post_photo> photos;        ///< Attached photos, in display order.
};

/**
 * @brief Validated request body for publishing a trip post.
 */
struct new_post {
    std::int64_t site_id{};                ///< Id of the dive site; positive.
    std::string title;                     ///< Trimmed, non-empty title.
    std::string content;                   ///< Body text; may be empty.
    std::optional<std::string> dive_date;  ///< Date of the dive, a valid YYYY-MM-DD date.
    std::optional<double> max_depth_m;     ///< Maximum depth in meters, rounded to one decimal place.
    std::string visibility = "public";     ///< "public" or "private".
    std::vector<post_photo> photos;        ///< Photos uploaded by the author, in display order.
};

/**
 * @brief Validates and parses the request body of POST /api/posts.
 * @param body Parsed JSON request body.
 * @param author_id Id of the author; used to check that the photos were uploaded by the author.
 * @return The validated post on success. An error message for the user when the body is not an object
 *         or a field is missing, has the wrong type, exceeds one of the limits above, or a photo key
 *         does not belong to the author.
 */
tl::expected<new_post, std::string> parse_new_post(const Json::Value& body, std::int64_t author_id);

/**
 * @brief Checks whether a string is a YYYY-MM-DD date that really exists.
 * @param text Text to check.
 * @return `true` for an existing calendar date in exactly the format YYYY-MM-DD; `false` otherwise
 *         (something like 2023-02-30 does not count).
 */
bool is_valid_date(std::string_view text);

/**
 * @brief Serializes a list of photos to a JSON array; used when writing to the database.
 * @param photos Photos to serialize.
 * @return An array of objects with the fields `key`, `width` and `height`; absent dimensions are null.
 */
Json::Value photos_to_json(const std::vector<post_photo>& photos);

/**
 * @brief Parses the photo array that `json_agg` produces in the database.
 * @param json JSON array of objects with the fields `key`, `width` and `height`.
 * @return The photos in array order; a dimension that is not an integer becomes an empty optional.
 */
std::vector<post_photo> photos_from_json(const Json::Value& json);

/**
 * @brief A callable that turns an object key into an accessible URL.
 *
 * It is a template parameter so that serialization does not depend on a concrete storage implementation;
 * a test can pass a simple lambda.
 *
 * @tparam F Callable taking a `std::string_view` and returning something convertible to `std::string`.
 */
template <typename F>
concept photo_url_signer = std::invocable<F, std::string_view> &&
                         std::convertible_to<std::invoke_result_t<F, std::string_view>, std::string>;

namespace detail {
/**
 * @brief Converts every field of a trip post except the photos to JSON.
 * @param post Post to convert.
 * @return A JSON object with the fields `id`, `site_id`, `author` (`id` and `nickname`), `title`,
 *         `content`, `dive_date`, `max_depth_m`, `visibility` and `created_at`; absent optional values
 *         are null.
 */
Json::Value post_to_json_without_photos(const trip_post& post);
}

/**
 * @brief Converts a trip post to the JSON sent to clients.
 *
 * Photos appear with a URL instead of their object key.
 *
 * @tparam F Type of the URL signer; see @ref photo_url_signer.
 * @param post Post to convert.
 * @param sign_url Called once per photo with its object key; returns the URL to put in the response.
 * @return The fields of @ref detail::post_to_json_without_photos plus `photos`, an array of objects
 *         with the fields `url`, `width` and `height`.
 */
template <photo_url_signer F>
Json::Value to_json(const trip_post& post, const F& sign_url) {
    Json::Value json = detail::post_to_json_without_photos(post);

    Json::Value photos{Json::arrayValue};
    for (const post_photo& photo : post.photos) {
        Json::Value item;
        item["url"] = std::string{sign_url(std::string_view{photo.key})};
        item["width"] = photo.width ? Json::Value{*photo.width} : Json::Value{};
        item["height"] = photo.height ? Json::Value{*photo.height} : Json::Value{};
        photos.append(std::move(item));
    }
    json["photos"] = std::move(photos);
    return json;
}

}  // namespace divingmap

#endif  // DIVINGMAP_POSTS_POST_H
