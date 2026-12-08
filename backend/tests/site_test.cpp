/**
 * @file site_test.cpp
 * @brief Unit tests for dive sites: parsing of the create-site request and serialization to GeoJSON.
 */
#include <string>
#include <vector>

#include <catch2/catch_test_macros.hpp>

#include "sites/site.h"

using divingmap::parse_new_site;
using divingmap::dive_site;

namespace {

/**
 * @brief Builds a valid request body for creating a dive site.
 * @return JSON object with the fields "name", "lon" and "lat" and no "country".
 */
Json::Value valid_body() {
    Json::Value body;
    body["name"] = "Goat Island";
    body["lon"] = 174.797;
    body["lat"] = -36.268;
    return body;
}

}  // namespace

TEST_CASE("解析合法的新建潜点请求") {
    Json::Value body = valid_body();
    body["name"] = "  山羊岛 Goat Island \n";
    body["country"] = " NZ ";

    const auto site = parse_new_site(body);

    REQUIRE(site.has_value());
    CHECK(site->name == "山羊岛 Goat Island");
    CHECK(site->lon == 174.797);
    CHECK(site->lat == -36.268);
    CHECK(site->country == "NZ");
}

TEST_CASE("country 可省略，空白视为未提供") {
    CHECK(parse_new_site(valid_body())->country == std::nullopt);

    Json::Value body = valid_body();
    body["country"] = "   ";
    CHECK(parse_new_site(body)->country == std::nullopt);
}

TEST_CASE("拒绝不合法的名称") {
    Json::Value body = valid_body();

    body["name"] = "   ";
    CHECK_FALSE(parse_new_site(body).has_value());

    body["name"] = 42;
    CHECK_FALSE(parse_new_site(body).has_value());

    body.removeMember("name");
    CHECK_FALSE(parse_new_site(body).has_value());
}

TEST_CASE("名称长度按字符而不是字节计算") {
    Json::Value body = valid_body();

    // Each Chinese character takes 3 bytes in UTF-8.
    std::string name;
    for (std::size_t i = 0; i < divingmap::max_site_name_length; ++i) {
        name += "潜";
    }
    body["name"] = name;
    CHECK(parse_new_site(body).has_value());

    body["name"] = name + "点";
    CHECK_FALSE(parse_new_site(body).has_value());
}

TEST_CASE("拒绝不合法的坐标") {
    Json::Value body = valid_body();
    body["lon"] = 180.5;
    CHECK_FALSE(parse_new_site(body).has_value());

    body = valid_body();
    body["lat"] = -90.5;
    CHECK_FALSE(parse_new_site(body).has_value());

    body = valid_body();
    body["lat"] = "south";
    CHECK_FALSE(parse_new_site(body).has_value());

    body = valid_body();
    body.removeMember("lon");
    CHECK_FALSE(parse_new_site(body).has_value());

    CHECK_FALSE(parse_new_site(Json::Value{Json::arrayValue}).has_value());
}

TEST_CASE("潜点序列化为 GeoJSON") {
    const std::vector<dive_site> sites{
        dive_site{.id = 7, .name = "Poor Knights", .lon = 174.737, .lat = -35.468, .country = "NZ", .post_count = 3,
             .visited = true},
        dive_site{.id = 8, .name = "无名礁", .lon = -173.98, .lat = -18.65, .country = std::nullopt, .post_count = 0,
             .visited = false},
    };

    const Json::Value collection = divingmap::to_feature_collection(sites);

    CHECK(collection["type"] == "FeatureCollection");
    REQUIRE(collection["features"].size() == 2);

    const Json::Value& first = collection["features"][0];
    CHECK(first["type"] == "Feature");
    CHECK(first["id"].asInt64() == 7);
    CHECK(first["geometry"]["type"] == "Point");
    // GeoJSON orders coordinates as [longitude, latitude].
    CHECK(first["geometry"]["coordinates"][0].asDouble() == 174.737);
    CHECK(first["geometry"]["coordinates"][1].asDouble() == -35.468);
    CHECK(first["properties"]["name"] == "Poor Knights");
    CHECK(first["properties"]["post_count"].asInt64() == 3);

    CHECK(first["properties"]["visited"] == true);
    CHECK(first["properties"]["deletable"] == false);

    CHECK(collection["features"][1]["properties"]["country"].isNull());
    CHECK(collection["features"][1]["properties"]["visited"] == false);
}
