/**
 * @file mercator.h
 * @brief Conversion between longitude/latitude and Web Mercator world coordinates.
 */
#ifndef DIVINGMAP_GEO_MERCATOR_H
#define DIVINGMAP_GEO_MERCATOR_H

#include <algorithm>
#include <cmath>
#include <numbers>

namespace divingmap {

/**
 * @brief A point in "world coordinates" of the Web Mercator projection.
 *
 * The whole world is mapped onto the square [0, 1] × [0, 1]: x runs from west (-180°) to east (180°),
 * y runs from north to south. The tiles and zoom levels of web maps are built on top of it: level z
 * cuts each side of this square into 2^z tiles.
 */
struct world_point {
    double x{};  ///< Horizontal position; 0 is 180° west, 1 is 180° east.
    double y{};  ///< Vertical position; 0 is the northern edge, 1 is the southern edge.
};

/**
 * @brief A geographic coordinate, in degrees.
 */
struct lon_lat {
    double lon{};  ///< Longitude.
    double lat{};  ///< Latitude.
};

/**
 * @brief Latitude at which web maps cut off the Mercator projection, in degrees.
 *
 * The Mercator projection goes to infinity at the poles. Web maps cut it off at this latitude by
 * convention, which makes the world exactly square.
 */
inline constexpr double max_mercator_latitude = 85.0511287798066;

/**
 * @brief Projects a geographic coordinate to world coordinates.
 * @param lon Longitude in degrees.
 * @param lat Latitude in degrees; clamped to ±@ref max_mercator_latitude before projecting.
 * @return The corresponding point in the unit square.
 */
inline world_point to_world(double lon, double lat) {
    const double clamped = std::clamp(lat, -max_mercator_latitude, max_mercator_latitude);
    const double radians = clamped * std::numbers::pi / 180.0;
    return world_point{
        .x = (lon + 180.0) / 360.0,
        .y = (1.0 - std::asinh(std::tan(radians)) / std::numbers::pi) / 2.0,
    };
}

/**
 * @brief Converts world coordinates back to a geographic coordinate; the inverse of @ref to_world.
 * @param point Point in the unit square.
 * @return Longitude and latitude in degrees.
 */
inline lon_lat from_world(world_point point) {
    return lon_lat{
        .lon = point.x * 360.0 - 180.0,
        .lat = std::atan(std::sinh(std::numbers::pi * (1.0 - 2.0 * point.y))) * 180.0 / std::numbers::pi,
    };
}

}  // namespace divingmap

#endif  // DIVINGMAP_GEO_MERCATOR_H
