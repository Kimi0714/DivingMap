/**
 * @file site.h
 * @brief Dive site data types, request validation and GeoJSON serialization.
 */
#ifndef DIVINGMAP_SITES_SITE_H
#define DIVINGMAP_SITES_SITE_H

#include <concepts>
#include <cstdint>
#include <optional>
#include <ranges>
#include <string>

#include <json/json.h>
#include <tl/expected.hpp>

namespace divingmap {

/**
 * @brief A dive site, as seen by the current viewer.
 */
struct dive_site {
    std::int64_t id{};                   ///< Database id.
    std::string name;                    ///< Display name.
    double lon{};                        ///< Longitude in degrees.
    double lat{};                        ///< Latitude in degrees.
    std::optional<std::string> country;  ///< Country, if one was given.
    std::int64_t post_count{};           ///< Number of public trip posts about this site.
    /// Whether the logged-in user has marked the site as visited; always `false` for anonymous access.
    bool visited{};
    /// Whether the logged-in user may delete the site: they created it, and nobody else has visited it
    /// or written a trip post about it.
    bool deletable{};
};

/**
 * @brief Validated request body for creating a dive site.
 */
struct new_site {
    std::string name;                    ///< Trimmed, non-empty name.
    double lon{};                        ///< Longitude in degrees, within [-180, 180].
    double lat{};                        ///< Latitude in degrees, within [-90, 90].
    std::optional<std::string> country;  ///< Trimmed country; empty optional when absent or blank.
};

/**
 * @brief Maximum length of a dive site name, counted in Unicode code points.
 */
inline constexpr std::size_t max_site_name_length = 80;

/**
 * @brief Validates and parses the JSON request body of POST /api/sites.
 * @param body Parsed JSON request body.
 * @return The validated site on success. An error message for the user when the body is not an
 *         object, `name` is not a string, is blank or is longer than @ref max_site_name_length code
 *         points, `lon` or `lat` is not a number or is out of range, or `country` is neither null nor
 *         a string.
 */
tl::expected<new_site, std::string> parse_new_site(const Json::Value& body);

/**
 * @brief Converts a dive site to a GeoJSON Feature.
 * @param site Site to convert.
 * @return A GeoJSON Feature with the site id as feature id, a Point geometry, and the properties `id`,
 *         `name`, `country` (null when absent), `post_count`, `visited` and `deletable`.
 */
Json::Value to_feature(const dive_site& site);

/**
 * @brief Converts any range of @ref dive_site to a GeoJSON FeatureCollection.
 * @tparam R Input range whose elements are convertible to `const dive_site&`.
 * @param sites Sites to convert.
 * @return A GeoJSON FeatureCollection with one feature per site, in range order.
 */
template <std::ranges::input_range R>
    requires std::convertible_to<std::ranges::range_reference_t<R>, const dive_site&>
Json::Value to_feature_collection(R&& sites) {
    Json::Value features{Json::arrayValue};
    for (const dive_site& site : sites) {
        features.append(to_feature(site));
    }

    Json::Value collection;
    collection["type"] = "FeatureCollection";
    collection["features"] = std::move(features);
    return collection;
}

}  // namespace divingmap

#endif  // DIVINGMAP_SITES_SITE_H
