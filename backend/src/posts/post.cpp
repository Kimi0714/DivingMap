/**
 * @file post.cpp
 * @brief Implementation of trip post request validation and JSON serialization.
 */
#include "posts/post.h"

#include <algorithm>
#include <cctype>
#include <charconv>
#include <chrono>
#include <cmath>

#include <fmt/format.h>

#include "storage/object_storage.h"
#include "util/text.h"

namespace divingmap {

namespace {

/**
 * @brief Error type returned by the parsing functions in this file.
 */
using parse_error = tl::unexpected<std::string>;

/**
 * @brief Parses a string that consists of decimal digits only.
 *
 * `from_chars` itself would accept a leading minus sign, so that is ruled out first.
 *
 * @param text Text to parse.
 * @return The value on success. `std::nullopt` when the text is empty, contains a non-digit character,
 *         or does not fit in an `int`.
 */
std::optional<int> parse_digits(std::string_view text) {
    if (!std::ranges::all_of(text, [](unsigned char c) { return std::isdigit(c) != 0; })) {
        return std::nullopt;
    }
    int value{};
    const auto [end, ec] = std::from_chars(text.data(), text.data() + text.size(), value);
    if (ec != std::errc{} || end != text.data() + text.size()) {
        return std::nullopt;
    }
    return value;
}

/**
 * @brief Reads the width or height of a photo.
 *
 * The field may be omitted; when it is given it must be an integer within a reasonable range.
 *
 * @param photo JSON object describing one photo.
 * @param key Name of the field: "width" or "height".
 * @return On success the dimension, or an empty optional when the field is absent or null. An error
 *         message when the value is not an integer between 1 and @ref max_image_dimension.
 */
tl::expected<std::optional<int>, std::string> read_dimension(const Json::Value& photo, const char* key) {
    const Json::Value& value = photo[key];
    if (value.isNull()) {
        return std::optional<int>{};
    }
    if (!value.isInt() || value.asInt() < 1 || value.asInt() > max_image_dimension) {
        return parse_error{fmt::format("照片的 {} 必须是 1 到 {} 之间的整数", key, max_image_dimension)};
    }
    return std::optional{value.asInt()};
}

/**
 * @brief Reads and validates the `photos` field of a new post.
 * @param value Value of the field; null or absent means no photos.
 * @param author_id Id of the author; every photo key must belong to this user.
 * @return The photos on success. An error message when the value is not an array, has more than
 *         @ref max_photos_per_post items, an item is not an object with a string `key`, a key was not
 *         generated for this author, or a dimension is invalid.
 */
tl::expected<std::vector<post_photo>, std::string> read_photos(const Json::Value& value, std::int64_t author_id) {
    std::vector<post_photo> photos;
    if (value.isNull()) {
        return photos;
    }
    if (!value.isArray()) {
        return parse_error{"photos 必须是数组"};
    }
    if (value.size() > max_photos_per_post) {
        return parse_error{fmt::format("一篇游记最多 {} 张照片", max_photos_per_post)};
    }

    for (const Json::Value& item : value) {
        if (!item.isObject() || !item["key"].isString()) {
            return parse_error{"photos 的每一项必须是带 key 的对象"};
        }
        std::string key = item["key"].asString();
        if (!is_photo_key_of(key, author_id)) {
            return parse_error{"只能使用自己上传的照片"};
        }
        const auto width = read_dimension(item, "width");
        if (!width) {
            return parse_error{width.error()};
        }
        const auto height = read_dimension(item, "height");
        if (!height) {
            return parse_error{height.error()};
        }
        photos.push_back(post_photo{.key = std::move(key), .width = *width, .height = *height});
    }
    return photos;
}

}  // namespace

/**
 * @brief Checks whether a string is a YYYY-MM-DD date that really exists.
 * @param text Text to check.
 * @return `true` for an existing calendar date in exactly the format YYYY-MM-DD; `false` otherwise.
 */
bool is_valid_date(std::string_view text) {
    // Fixed format YYYY-MM-DD.
    if (text.size() != 10 || text[4] != '-' || text[7] != '-') {
        return false;
    }
    const auto year = parse_digits(text.substr(0, 4));
    const auto month = parse_digits(text.substr(5, 2));
    const auto day = parse_digits(text.substr(8, 2));
    if (!year || !month || !day || *month < 1 || *day < 1) {
        return false;
    }
    // year_month_day::ok() knows how many days each month has, and knows about leap years.
    const std::chrono::year_month_day date{std::chrono::year{*year},
                                           std::chrono::month{static_cast<unsigned>(*month)},
                                           std::chrono::day{static_cast<unsigned>(*day)}};
    return date.ok();
}

/**
 * @brief Validates and parses the request body of POST /api/posts.
 *
 * `site_id` and `title` are required. `content`, `dive_date`, `max_depth_m`, `visibility` and `photos`
 * are optional; `visibility` defaults to "public".
 *
 * @param body Parsed JSON request body.
 * @param author_id Id of the author; used to check that the photos were uploaded by the author.
 * @return The validated post on success. An error message for the user when the body is not an object
 *         or a field has the wrong type, is out of range, or a photo key does not belong to the author.
 */
tl::expected<new_post, std::string> parse_new_post(const Json::Value& body, std::int64_t author_id) {
    if (!body.isObject()) {
        return parse_error{"请求体必须是 JSON 对象"};
    }

    new_post post;

    if (!body["site_id"].isInt64() || body["site_id"].asInt64() <= 0) {
        return parse_error{"site_id 必须是正整数"};
    }
    post.site_id = body["site_id"].asInt64();

    if (!body["title"].isString()) {
        return parse_error{"title 必须是字符串"};
    }
    const std::string raw_title = body["title"].asString();
    post.title = std::string{trim(raw_title)};
    if (post.title.empty()) {
        return parse_error{"标题不能为空"};
    }
    if (count_code_points(post.title) > max_post_title_length) {
        return parse_error{fmt::format("标题不能超过 {} 个字符", max_post_title_length)};
    }

    if (const Json::Value& content = body["content"]; !content.isNull()) {
        if (!content.isString()) {
            return parse_error{"content 必须是字符串"};
        }
        post.content = content.asString();
        if (post.content.size() > max_post_content_bytes) {
            return parse_error{"正文太长了"};
        }
    }

    if (const Json::Value& date = body["dive_date"]; !date.isNull()) {
        if (!date.isString() || !is_valid_date(date.asString())) {
            return parse_error{"dive_date 必须是 YYYY-MM-DD 格式的日期"};
        }
        post.dive_date = date.asString();
    }

    if (const Json::Value& depth = body["max_depth_m"]; !depth.isNull()) {
        if (!depth.isNumeric() || !(depth.asDouble() >= 0.0 && depth.asDouble() <= max_depth_meters)) {
            return parse_error{fmt::format("max_depth_m 必须在 0 到 {} 之间", max_depth_meters)};
        }
        // The database stores only one decimal place.
        post.max_depth_m = std::round(depth.asDouble() * 10.0) / 10.0;
    }

    if (const Json::Value& visibility = body["visibility"]; !visibility.isNull()) {
        if (!visibility.isString() || (visibility.asString() != "public" && visibility.asString() != "private")) {
            return parse_error{"visibility 只能是 public 或 private"};
        }
        post.visibility = visibility.asString();
    }

    auto photos = read_photos(body["photos"], author_id);
    if (!photos) {
        return parse_error{photos.error()};
    }
    post.photos = std::move(*photos);

    return post;
}

/**
 * @brief Serializes a list of photos to a JSON array; used when writing to the database.
 * @param photos Photos to serialize.
 * @return An array of objects with the fields `key`, `width` and `height`; absent dimensions are null.
 */
Json::Value photos_to_json(const std::vector<post_photo>& photos) {
    Json::Value array{Json::arrayValue};
    for (const post_photo& photo : photos) {
        Json::Value item;
        item["key"] = photo.key;
        item["width"] = photo.width ? Json::Value{*photo.width} : Json::Value{};
        item["height"] = photo.height ? Json::Value{*photo.height} : Json::Value{};
        array.append(std::move(item));
    }
    return array;
}

/**
 * @brief Parses the photo array that `json_agg` produces in the database.
 * @param json JSON array of objects with the fields `key`, `width` and `height`.
 * @return The photos in array order; a dimension that is not an integer becomes an empty optional.
 */
std::vector<post_photo> photos_from_json(const Json::Value& json) {
    std::vector<post_photo> photos;
    photos.reserve(json.size());
    for (const Json::Value& item : json) {
        photos.push_back(post_photo{
            .key = item["key"].asString(),
            .width = item["width"].isInt() ? std::optional{item["width"].asInt()} : std::nullopt,
            .height = item["height"].isInt() ? std::optional{item["height"].asInt()} : std::nullopt,
        });
    }
    return photos;
}

/**
 * @brief Converts every field of a trip post except the photos to JSON.
 * @param post Post to convert.
 * @return A JSON object with the fields `id`, `site_id`, `author`, `title`, `content`, `dive_date`,
 *         `max_depth_m`, `visibility` and `created_at`; absent optional values are null.
 */
Json::Value detail::post_to_json_without_photos(const trip_post& post) {
    Json::Value author;
    author["id"] = static_cast<Json::Int64>(post.author_id);
    author["nickname"] = post.author_nickname;

    Json::Value json;
    json["id"] = static_cast<Json::Int64>(post.id);
    json["site_id"] = static_cast<Json::Int64>(post.site_id);
    json["author"] = std::move(author);
    json["title"] = post.title;
    json["content"] = post.content;
    json["dive_date"] = post.dive_date ? Json::Value{*post.dive_date} : Json::Value{};
    json["max_depth_m"] = post.max_depth_m ? Json::Value{*post.max_depth_m} : Json::Value{};
    json["visibility"] = post.visibility;
    json["created_at"] = post.created_at;
    return json;
}

}  // namespace divingmap
