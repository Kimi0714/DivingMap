/**
 * @file cluster.h
 * @brief Grid-based clustering of dive sites for the map.
 *
 * Declares the world-aligned grid, the clustering algorithm, and the conversion of a cluster to a
 * GeoJSON feature.
 */
#ifndef DIVINGMAP_GEO_CLUSTER_H
#define DIVINGMAP_GEO_CLUSTER_H

#include <algorithm>
#include <concepts>
#include <cstdint>
#include <iterator>
#include <ranges>
#include <utility>
#include <vector>

#include <json/json.h>

#include "geo/bbox.h"
#include "geo/mercator.h"

namespace divingmap {

/// @name Grid
///
/// How clustering works: the world is cut into equally sized square cells for the current zoom level,
/// and the dive sites that fall into the same cell are merged into one circle. The cells are aligned
/// to the whole world and do not depend on which part the user is currently looking at, so the circles
/// do not change while the map is dragged.
/// @{

/**
 * @brief Base-2 logarithm of the number of cells along each side of a tile.
 *
 * Each side of a tile is cut into 2^3 = 8 cells. A tile is 512 pixels on screen, so a cell is 64 pixels
 * wide (between 64 and 128 when the zoom level has a fractional part). The cells only decide which
 * sites are merged; the circle itself is drawn at the centroid of its members, so the circles do not
 * look as if they were arranged in a grid.
 */
inline constexpr int cells_per_tile_log2 = 3;

/**
 * @brief Zoom level from which clustering stops.
 *
 * At this level and above, sites are no longer clustered and every dive site is shown on its own.
 */
inline constexpr int max_cluster_zoom = 12;

/**
 * @brief Lowest zoom level; smaller values are clamped to it.
 */
inline constexpr int min_zoom = 0;

/**
 * @brief Highest zoom level; larger values are clamped to it.
 */
inline constexpr int max_zoom = 24;

/**
 * @brief Number of cells along each side of the world at a zoom level.
 * @param zoom Zoom level; clamped to [@ref min_zoom, @ref max_zoom].
 * @return `2^(zoom + cells_per_tile_log2)`.
 */
constexpr std::int64_t cells_per_axis(int zoom) noexcept {
    return std::int64_t{1} << (std::clamp(zoom, min_zoom, max_zoom) + cells_per_tile_log2);
}

/**
 * @brief Column and row number of a grid cell.
 */
struct grid_cell {
    std::int64_t x{};  ///< Column number, counted from 180° west.
    std::int64_t y{};  ///< Row number, counted from the north.

    /// The defaulted three-way comparison compares the members in declaration order: x first, then y
    /// when x is equal. Clustering only requires that points of the same cell end up next to each
    /// other after sorting and does not care about the actual order, but a fixed order makes the
    /// output predictable and easy to test.
    friend constexpr auto operator<=>(const grid_cell&, const grid_cell&) = default;
};

/**
 * @brief Determines the cell a coordinate falls into.
 * @param lon Longitude in degrees.
 * @param lat Latitude in degrees.
 * @param zoom Zoom level; clamped to [@ref min_zoom, @ref max_zoom].
 * @return The cell containing the coordinate. Coordinates outside the projected world are assigned to
 *         the nearest edge cell.
 */
grid_cell cell_of(double lon, double lat, int zoom);

/**
 * @brief Expands a query rectangle outwards to cell boundaries.
 *
 * This must be done before clustering: if the rectangle cut a cell apart, only part of the dive sites
 * in that cell would be found and the number on that circle would be too small.
 *
 * @param bbox Query rectangle; it may cross the 180° meridian.
 * @param zoom Zoom level that defines the grid.
 * @return A rectangle that covers every cell touched by `bbox`. It reaches the pole when it touches
 *         the outermost row, and spans all longitudes when the expanded ends of a rectangle that
 *         crosses the 180° meridian meet.
 */
bounding_box expand_to_grid(const bounding_box& bbox, int zoom);

/// @}

/// @name Clustering
/// @{

/**
 * @brief One cluster circle.
 */
struct site_cluster {
    double lon{};  ///< Longitude of the display position: the centroid (mean coordinate) of the member sites.
    double lat{};  ///< Latitude of the display position.
    std::int64_t point_count{};    ///< Number of dive sites in the cluster.
    std::int64_t post_count{};     ///< Total number of trip posts of these dive sites.
    std::int64_t visited_count{};  ///< How many of them the current user has visited.
    /// Bounding box of the member sites; clicking the circle zooms the map to this extent.
    bounding_box bounds;
};

/**
 * @brief A point that can take part in clustering: it has coordinates, a post count and a "visited" flag.
 *
 * Using a concept instead of hard-coding `dive_site` keeps the clustering algorithm independent of the
 * other fields of a dive site, so tests can use a very small structure.
 *
 * @tparam T Point type with members `lon`, `lat`, `post_count` and `visited`.
 */
template <typename T>
concept cluster_point = requires(const T& point) {
    { point.lon } -> std::convertible_to<double>;
    { point.lat } -> std::convertible_to<double>;
    { point.post_count } -> std::convertible_to<std::int64_t>;
    { point.visited } -> std::convertible_to<bool>;
};

/**
 * @brief Result of clustering a set of points.
 * @tparam T Point type.
 */
template <typename T>
struct cluster_result {
    std::vector<site_cluster> clusters;  ///< Cells that contain two or more dive sites.
    std::vector<T> singles;              ///< Dive sites that are alone in their cell, returned unchanged.
};

namespace detail {

/**
 * @brief Creates a cluster with no members.
 *
 * Usage takes three steps: @ref make_empty_cluster, then @ref add_to_cluster for every member, then
 * @ref finish_cluster. While members are being added, `lon`/`lat` hold the sum of the coordinates;
 * @ref finish_cluster divides it by the count to obtain the centroid.
 *
 * @return A cluster with zero counts and an inverted ("empty") bounding box.
 */
site_cluster make_empty_cluster();

/**
 * @brief Adds one member to a cluster that is being accumulated.
 * @param cluster Cluster created by @ref make_empty_cluster and not finished yet.
 * @param lon Longitude of the member, in degrees.
 * @param lat Latitude of the member, in degrees.
 * @param post_count Number of trip posts of the member.
 * @param visited Whether the current user has visited the member.
 */
void add_to_cluster(site_cluster& cluster, double lon, double lat, std::int64_t post_count, bool visited);

/**
 * @brief Turns the accumulated coordinate sums into the centroid.
 * @param cluster Cluster with at least one member.
 */
void finish_cluster(site_cluster& cluster);

}  // namespace detail

/**
 * @brief Clusters points by grid cell.
 *
 * Time complexity is O(n log n): compute the cell of every point, sort by cell, then merge adjacent
 * points of the same cell. At @ref max_cluster_zoom and above nothing is clustered and all points are
 * returned as singles.
 *
 * @tparam R Forward range whose value type satisfies @ref cluster_point and is copyable.
 * @param points Points to cluster.
 * @param zoom Zoom level that defines the grid.
 * @return The clusters (cells with two or more points) and the single points (copied from the input).
 *         The output is deterministic: cells are ordered by column then row, and points of the same
 *         cell keep their input order.
 */
template <std::ranges::forward_range R>
    requires cluster_point<std::ranges::range_value_t<R>> && std::copyable<std::ranges::range_value_t<R>>
cluster_result<std::ranges::range_value_t<R>> cluster_by_grid(R&& points, int zoom) {
    using point_type = std::ranges::range_value_t<R>;
    using iterator_type = std::ranges::iterator_t<R>;

    cluster_result<point_type> result;

    if (zoom >= max_cluster_zoom) {
        std::ranges::copy(points, std::back_inserter(result.singles));
        return result;
    }

    // Sort only small (cell, iterator) objects instead of moving the points themselves.
    std::vector<std::pair<grid_cell, iterator_type>> keyed;
    if constexpr (std::ranges::sized_range<R>) {
        keyed.reserve(std::ranges::size(points));
    }
    for (auto it = std::ranges::begin(points); it != std::ranges::end(points); ++it) {
        keyed.emplace_back(cell_of(it->lon, it->lat, zoom), it);
    }
    // stable_sort keeps the points of one cell in input order, which makes the output deterministic.
    std::ranges::stable_sort(keyed, {}, &std::pair<grid_cell, iterator_type>::first);

    for (auto group_begin = keyed.begin(); group_begin != keyed.end();) {
        const grid_cell cell = group_begin->first;
        const auto group_end =
            std::ranges::find_if(group_begin, keyed.end(), [&](const auto& entry) { return entry.first != cell; });

        if (std::ranges::distance(group_begin, group_end) == 1) {
            result.singles.push_back(*group_begin->second);
        } else {
            site_cluster cluster = detail::make_empty_cluster();
            for (const auto& [_, it] : std::ranges::subrange(group_begin, group_end)) {
                detail::add_to_cluster(cluster, it->lon, it->lat, it->post_count, it->visited);
            }
            detail::finish_cluster(cluster);
            result.clusters.push_back(cluster);
        }
        group_begin = group_end;
    }
    return result;
}

/**
 * @brief Converts a cluster to a GeoJSON Feature.
 *
 * The feature carries a `point_count` property, which the frontend uses to tell cluster circles from
 * single dive sites.
 *
 * @param cluster Finished cluster.
 * @return A GeoJSON Feature with a Point geometry at the centroid and the properties `point_count`,
 *         `post_count`, `visited_count`, `west`, `south`, `east` and `north`.
 */
Json::Value to_feature(const site_cluster& cluster);

/// @}

}  // namespace divingmap

#endif  // DIVINGMAP_GEO_CLUSTER_H
