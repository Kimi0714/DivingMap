/**
 * @file post_test.cpp
 * @brief Unit tests for trip reports (posts): parsing and validation of new posts, and their JSON serialization.
 */
#include <string>

#include <catch2/catch_test_macros.hpp>

#include "posts/post.h"

using divingmap::parse_new_post;

namespace {

/** @brief User id of the author on whose behalf the test requests are parsed. */
constexpr std::int64_t author_id = 42;
/** @brief A well-formed photo object key that belongs to author_id. */
const std::string own_key = "photos/42/0123456789abcdef0123456789abcdef.jpg";

/**
 * @brief Builds a request body for a new trip report that contains only the required fields.
 * @return JSON object with the fields "site_id" and "title".
 */
Json::Value valid_body() {
    Json::Value body;
    body["site_id"] = 7;
    body["title"] = "第一次夜潜";
    return body;
}

/**
 * @brief Builds one entry of the "photos" array of a new trip report.
 * @param key Object storage key of the photo.
 * @return JSON object with the given "key" and a fixed "width" of 4000 and "height" of 3000.
 */
Json::Value photo(const std::string& key) {
    Json::Value item;
    item["key"] = key;
    item["width"] = 4000;
    item["height"] = 3000;
    return item;
}

}  // namespace

TEST_CASE("只有必填项的游记使用默认值") {
    const auto post = parse_new_post(valid_body(), author_id);

    REQUIRE(post.has_value());
    CHECK(post->site_id == 7);
    CHECK(post->title == "第一次夜潜");
    CHECK(post->content.empty());
    CHECK(post->dive_date == std::nullopt);
    CHECK(post->max_depth_m == std::nullopt);
    CHECK(post->visibility == "public");
    CHECK(post->photos.empty());
}

TEST_CASE("解析完整的游记") {
    Json::Value body = valid_body();
    body["title"] = "  Northern Arch ";
    body["content"] = "能见度 20 米。\n看到了蝠鲼！";
    body["dive_date"] = "2026-11-28";
    body["max_depth_m"] = 28.46;
    body["visibility"] = "private";
    body["photos"].append(photo(own_key));

    const auto post = parse_new_post(body, author_id);

    REQUIRE(post.has_value());
    CHECK(post->title == "Northern Arch");
    CHECK(post->content == "能见度 20 米。\n看到了蝠鲼！");
    CHECK(post->dive_date == "2026-11-28");
    CHECK(post->max_depth_m == 28.5);
    CHECK(post->visibility == "private");
    REQUIRE(post->photos.size() == 1);
    CHECK(post->photos[0] == divingmap::post_photo{.key = own_key, .width = 4000, .height = 3000});
}

TEST_CASE("日期必须真实存在") {
    CHECK(divingmap::is_valid_date("2026-11-28"));
    CHECK(divingmap::is_valid_date("2024-02-29"));  // leap year

    for (const char* bad : {"", "2026-2-3", "2026/11/28", "20261128", "2026-13-01", "2026-00-10", "2026-11-31",
                            "2025-02-29", "2026-11-00", "abcd-ef-gh", "2026-11-28T00:00", "-026-11-28"}) {
        INFO("date: " << bad);
        CHECK_FALSE(divingmap::is_valid_date(bad));
    }
}

TEST_CASE("拒绝不合法的游记字段") {
    Json::Value body = valid_body();
    body["title"] = "   ";
    CHECK_FALSE(parse_new_post(body, author_id).has_value());

    body = valid_body();
    body["title"] = std::string(divingmap::max_post_title_length + 1, 'x');
    CHECK_FALSE(parse_new_post(body, author_id).has_value());

    body = valid_body();
    body["site_id"] = 0;
    CHECK_FALSE(parse_new_post(body, author_id).has_value());

    body = valid_body();
    body["site_id"] = "7";
    CHECK_FALSE(parse_new_post(body, author_id).has_value());

    body = valid_body();
    body["content"] = std::string(divingmap::max_post_content_bytes + 1, 'x');
    CHECK_FALSE(parse_new_post(body, author_id).has_value());

    body = valid_body();
    body["dive_date"] = "2026-02-30";
    CHECK_FALSE(parse_new_post(body, author_id).has_value());

    body = valid_body();
    body["max_depth_m"] = -1;
    CHECK_FALSE(parse_new_post(body, author_id).has_value());

    body = valid_body();
    body["max_depth_m"] = 1000;
    CHECK_FALSE(parse_new_post(body, author_id).has_value());

    body = valid_body();
    body["visibility"] = "friends";
    CHECK_FALSE(parse_new_post(body, author_id).has_value());
}

TEST_CASE("只能引用自己上传的照片") {
    Json::Value body = valid_body();
    body["photos"].append(photo("photos/7/0123456789abcdef0123456789abcdef.jpg"));
    CHECK_FALSE(parse_new_post(body, author_id).has_value());

    body = valid_body();
    body["photos"].append(photo("https://evil.example/x.jpg"));
    CHECK_FALSE(parse_new_post(body, author_id).has_value());
}

TEST_CASE("照片数量和尺寸有上限") {
    Json::Value body = valid_body();
    for (std::size_t i = 0; i < divingmap::max_photos_per_post; ++i) {
        body["photos"].append(photo(own_key));
    }
    CHECK(parse_new_post(body, author_id).has_value());

    body["photos"].append(photo(own_key));
    CHECK_FALSE(parse_new_post(body, author_id).has_value());

    body = valid_body();
    Json::Value huge = photo(own_key);
    huge["width"] = divingmap::max_image_dimension + 1;
    body["photos"].append(huge);
    CHECK_FALSE(parse_new_post(body, author_id).has_value());

    body = valid_body();
    Json::Value no_size;
    no_size["key"] = own_key;
    body["photos"].append(no_size);
    const auto post = parse_new_post(body, author_id);
    REQUIRE(post.has_value());
    CHECK(post->photos[0].width == std::nullopt);
}

TEST_CASE("照片列表可以往返序列化") {
    const std::vector<divingmap::post_photo> photos{
        {.key = own_key, .width = 800, .height = 600},
        {.key = "photos/42/ffffffffffffffffffffffffffffffff.png", .width = std::nullopt, .height = std::nullopt},
    };

    CHECK(divingmap::photos_from_json(divingmap::photos_to_json(photos)) == photos);
}

TEST_CASE("游记序列化时把对象键换成签名后的地址") {
    const divingmap::trip_post post{
        .id = 3,
        .site_id = 7,
        .author_id = author_id,
        .author_nickname = "小王",
        .title = "夜潜",
        .content = "很黑",
        .dive_date = "2026-11-28",
        .max_depth_m = std::nullopt,
        .visibility = "public",
        .created_at = "2026-12-01T08:30:00Z",
        .photos = {{.key = own_key, .width = 800, .height = 600}},
    };

    const Json::Value json =
        divingmap::to_json(post, [](std::string_view key) { return "https://cdn.test/" + std::string{key}; });

    CHECK(json["id"].asInt64() == 3);
    CHECK(json["author"]["id"].asInt64() == author_id);
    CHECK(json["author"]["nickname"] == "小王");
    CHECK(json["dive_date"] == "2026-11-28");
    CHECK(json["max_depth_m"].isNull());
    CHECK(json["created_at"] == "2026-12-01T08:30:00Z");
    REQUIRE(json["photos"].size() == 1);
    CHECK(json["photos"][0]["url"] == "https://cdn.test/" + own_key);
    CHECK(json["photos"][0]["width"] == 800);
    // The object key itself is not exposed to the client.
    CHECK_FALSE(json["photos"][0].isMember("key"));
}
