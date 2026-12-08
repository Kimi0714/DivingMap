/**
 * @file site.cpp
 * @brief Implementation of dive site request validation and GeoJSON serialization.
 */
#include "sites/site.h"

#include <string_view>

#include <fmt/format.h>

#include "util/text.h"

namespace divingmap {

namespace {

/**
 * @brief Reads a longitude or latitude field from a JSON object.
 * @param body JSON object to read from.
 * @param key Name of the field.
 * @param limit Largest allowed absolute value: 180 for a longitude, 90 for a latitude.
 * @return The number on success. An error message when the field is not numeric or lies outside
 *         [-limit, limit] (NaN is rejected too).
 */
tl::expected<double, std::string> read_coordinate(const Json::Value& body, const char* key, double limit) {
    const Json::Value& value = body[key];
    if (!value.isNumeric()) {
        return tl::unexpected(fmt::format("{} 必须是数字", key));
    }
    const double number = value.asDouble();
    if (!(number >= -limit && number <= limit)) {
        return tl::unexpected(fmt::format("{} 必须在 -{} 到 {} 之间", key, limit, limit));
    }
    return number;
}

}  // namespace

/**
 * @brief Validates and parses the JSON request body of POST /api/sites.
 * @param body Parsed JSON request body.
 * @return The validated site, with the name and country trimmed, on success. An error message for the
 *         user when the body is not an object, `name` is not a string, is blank or is too long, `lon` or
 *         `lat` is not a number or is out of range, or `country` is neither null nor a string. A blank
 *         country is treated as absent.
 */
tl::expected<new_site, std::string> parse_new_site(const Json::Value& body) {
    if (!body.isObject()) {
        return tl::unexpected(std::string{"请求体必须是 JSON 对象"});
    }

    if (!body["name"].isString()) {
        return tl::unexpected(std::string{"name 必须是字符串"});
    }
    const std::string raw_name = body["name"].asString();
    const std::string_view name = trim(raw_name);
    if (name.empty()) {
        return tl::unexpected(std::string{"name 不能为空"});
    }
    if (count_code_points(name) > max_site_name_length) {
        return tl::unexpected(fmt::format("name 不能超过 {} 个字符", max_site_name_length));
    }

    const auto lon = read_coordinate(body, "lon", 180.0);
    if (!lon) {
        return tl::unexpected(lon.error());
    }
    const auto lat = read_coordinate(body, "lat", 90.0);
    if (!lat) {
        return tl::unexpected(lat.error());
    }

    new_site site{.name = std::string{name}, .lon = *lon, .lat = *lat, .country = std::nullopt};

    if (const Json::Value& country = body["country"]; !country.isNull()) {
        if (!country.isString()) {
            return tl::unexpected(std::string{"country 必须是字符串"});
        }
        const std::string raw_country = country.asString();
        if (const std::string_view trimmed = trim(raw_country); !trimmed.empty()) {
            site.country = std::string{trimmed};
        }
    }
    return site;
}

/**
 * @brief Converts a dive site to a GeoJSON Feature.
 * @param site Site to convert.
 * @return A GeoJSON Feature with the site id as feature id, a Point geometry, and the properties `id`,
 *         `name`, `country` (null when absent), `post_count`, `visited` and `deletable`.
 */
Json::Value to_feature(const dive_site& site) {
    Json::Value coordinates{Json::arrayValue};
    coordinates.append(site.lon);
    coordinates.append(site.lat);

    Json::Value geometry;
    geometry["type"] = "Point";
    geometry["coordinates"] = std::move(coordinates);

    Json::Value properties;
    properties["id"] = static_cast<Json::Int64>(site.id);
    properties["name"] = site.name;
    properties["country"] = site.country ? Json::Value{*site.country} : Json::Value{};
    properties["post_count"] = static_cast<Json::Int64>(site.post_count);
    properties["visited"] = site.visited;
    properties["deletable"] = site.deletable;

    Json::Value feature;
    feature["type"] = "Feature";
    feature["id"] = static_cast<Json::Int64>(site.id);
    feature["geometry"] = std::move(geometry);
    feature["properties"] = std::move(properties);
    return feature;
}

}  // namespace divingmap
