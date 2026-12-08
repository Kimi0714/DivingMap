/**
 * @file cluster.cpp
 * @brief Implementation of the clustering grid and of the cluster accumulation helpers.
 */
#include "geo/cluster.h"

#include <algorithm>
#include <cmath>
#include <limits>

namespace divingmap {

namespace {

/**
 * @brief Determines which cell a world coordinate (0 to 1) falls into along one axis.
 * @param world_coordinate Coordinate in the unit interval.
 * @param cells Number of cells along the axis.
 * @return The cell index, clamped to [0, cells - 1]. The boundary value of exactly 1 is assigned to
 *         the last cell.
 */
std::int64_t cell_index(double world_coordinate, std::int64_t cells) {
    const auto index = static_cast<std::int64_t>(std::floor(world_coordinate * static_cast<double>(cells)));
    return std::clamp<std::int64_t>(index, 0, cells - 1);
}

}  // namespace

/**
 * @brief Determines the cell a coordinate falls into.
 * @param lon Longitude in degrees.
 * @param lat Latitude in degrees.
 * @param zoom Zoom level; clamped to [@ref min_zoom, @ref max_zoom].
 * @return The cell containing the coordinate.
 */
grid_cell cell_of(double lon, double lat, int zoom) {
    const std::int64_t cells = cells_per_axis(zoom);
    const world_point world = to_world(lon, lat);
    return grid_cell{.x = cell_index(world.x, cells), .y = cell_index(world.y, cells)};
}

/**
 * @brief Expands a query rectangle outwards to cell boundaries.
 * @param bbox Query rectangle; it may cross the 180° meridian.
 * @param zoom Zoom level that defines the grid.
 * @return A rectangle that covers every cell touched by `bbox`; see the declaration for the handling
 *         of the poles and of the 180° meridian.
 */
bounding_box expand_to_grid(const bounding_box& bbox, int zoom) {
    const std::int64_t cells = cells_per_axis(zoom);
    const auto n = static_cast<double>(cells);

    // The y axis of world coordinates points south, so north corresponds to the smaller row number.
    const grid_cell north_west = cell_of(bbox.west, bbox.north, zoom);
    const grid_cell south_east = cell_of(bbox.east, bbox.south, zoom);

    bounding_box expanded{
        .west = from_world({.x = static_cast<double>(north_west.x) / n, .y = 0.0}).lon,
        // The Mercator projection is cut off at ±85.05°, and points closer to the poles are assigned
        // to the outermost row of cells. So when the outermost row is touched, the range has to be
        // extended all the way to the pole for those points to be found.
        .south = south_east.y == cells - 1
                     ? -90.0
                     : from_world({.x = 0.0, .y = static_cast<double>(south_east.y + 1) / n}).lat,
        .east = from_world({.x = static_cast<double>(south_east.x + 1) / n, .y = 0.0}).lon,
        .north = north_west.y == 0 ? 90.0 : from_world({.x = 0.0, .y = static_cast<double>(north_west.y) / n}).lat,
    };

    // After a rectangle that crosses the 180° meridian has been expanded on both sides, its eastern
    // and western ends may touch or even overlap; in that case it actually goes all the way around
    // the globe.
    if (bbox.crosses_antimeridian() && north_west.x <= south_east.x + 1) {
        expanded.west = -180.0;
        expanded.east = 180.0;
    }
    return expanded;
}

/**
 * @brief Creates a cluster with no members.
 * @return A cluster with zero counts and an inverted ("empty") bounding box.
 */
site_cluster detail::make_empty_cluster() {
    constexpr double infinity = std::numeric_limits<double>::infinity();
    return site_cluster{
        .lon = 0.0,
        .lat = 0.0,
        .point_count = 0,
        .post_count = 0,
        .visited_count = 0,
        // Start from an "empty" bounding box; every added point stretches it.
        .bounds = bounding_box{.west = infinity, .south = infinity, .east = -infinity, .north = -infinity},
    };
}

/**
 * @brief Adds one member to a cluster that is being accumulated.
 *
 * Adds the coordinates to the running sums, updates the counts and stretches the bounding box.
 *
 * @param cluster Cluster created by @ref make_empty_cluster and not finished yet.
 * @param lon Longitude of the member, in degrees.
 * @param lat Latitude of the member, in degrees.
 * @param post_count Number of trip posts of the member.
 * @param visited Whether the current user has visited the member.
 */
void detail::add_to_cluster(site_cluster& cluster, double lon, double lat, std::int64_t post_count, bool visited) {
    cluster.lon += lon;
    cluster.lat += lat;
    cluster.point_count += 1;
    cluster.post_count += post_count;
    cluster.visited_count += visited ? 1 : 0;
    cluster.bounds.west = std::min(cluster.bounds.west, lon);
    cluster.bounds.east = std::max(cluster.bounds.east, lon);
    cluster.bounds.south = std::min(cluster.bounds.south, lat);
    cluster.bounds.north = std::max(cluster.bounds.north, lat);
}

/**
 * @brief Turns the accumulated coordinate sums into the centroid.
 * @param cluster Cluster with at least one member.
 */
void detail::finish_cluster(site_cluster& cluster) {
    // The longitudes of the points in one cell never straddle 180° (the cells are aligned to -180°),
    // so taking the plain average is safe. The cells are small, so the difference between the
    // arithmetic mean of longitude/latitude and the exact spherical centroid is negligible.
    const auto count = static_cast<double>(cluster.point_count);
    cluster.lon /= count;
    cluster.lat /= count;
}

/**
 * @brief Converts a cluster to a GeoJSON Feature.
 * @param cluster Finished cluster.
 * @return A GeoJSON Feature with a Point geometry at the centroid and the properties `point_count`,
 *         `post_count`, `visited_count`, `west`, `south`, `east` and `north`.
 */
Json::Value to_feature(const site_cluster& cluster) {
    Json::Value coordinates{Json::arrayValue};
    coordinates.append(cluster.lon);
    coordinates.append(cluster.lat);

    Json::Value geometry;
    geometry["type"] = "Point";
    geometry["coordinates"] = std::move(coordinates);

    Json::Value properties;
    properties["point_count"] = static_cast<Json::Int64>(cluster.point_count);
    properties["post_count"] = static_cast<Json::Int64>(cluster.post_count);
    properties["visited_count"] = static_cast<Json::Int64>(cluster.visited_count);
    // The bounding box is split into four scalars: when the map library hands the feature back to a
    // click event, nested arrays are converted to strings.
    properties["west"] = cluster.bounds.west;
    properties["south"] = cluster.bounds.south;
    properties["east"] = cluster.bounds.east;
    properties["north"] = cluster.bounds.north;

    Json::Value feature;
    feature["type"] = "Feature";
    feature["geometry"] = std::move(geometry);
    feature["properties"] = std::move(properties);
    return feature;
}

}  // namespace divingmap
