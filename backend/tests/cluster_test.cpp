/**
 * @file cluster_test.cpp
 * @brief Unit tests for grid clustering of map points: Web Mercator projection, grid cells, cluster_by_grid and
 *        expand_to_grid.
 */
#include <cstdint>
#include <list>
#include <numeric>
#include <random>
#include <vector>

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include "geo/cluster.h"
#include "geo/mercator.h"

using Catch::Approx;
using divingmap::bounding_box;
using divingmap::grid_cell;
using divingmap::cell_of;
using divingmap::cells_per_axis;
using divingmap::cluster_by_grid;
using divingmap::expand_to_grid;

namespace {

/**
 * @brief The smallest struct that satisfies the cluster_point concept.
 *
 * The clustering algorithm does not need to know the complete dive_site.
 */
struct test_point {
    int id{};
    double lon{};
    double lat{};
    std::int64_t post_count{};
    bool visited{};
};

static_assert(divingmap::cluster_point<test_point>);
static_assert(!divingmap::cluster_point<bounding_box>);

}  // namespace

// cells_per_axis is constexpr, so it can be verified at compile time.
static_assert(cells_per_axis(0) == 8);
static_assert(cells_per_axis(3) == 64);
static_assert(cells_per_axis(-5) == cells_per_axis(0));
static_assert(grid_cell{.x = 1, .y = 9} < grid_cell{.x = 2, .y = 0});

TEST_CASE("墨卡托投影把世界映射到单位正方形") {
    const auto origin = divingmap::to_world(0.0, 0.0);
    CHECK(origin.x == Approx(0.5));
    CHECK(origin.y == Approx(0.5));

    CHECK(divingmap::to_world(-180.0, 0.0).x == Approx(0.0));
    CHECK(divingmap::to_world(180.0, 0.0).x == Approx(1.0));
    CHECK(divingmap::to_world(0.0, divingmap::max_mercator_latitude).y == Approx(0.0).margin(1e-12));
    CHECK(divingmap::to_world(0.0, -divingmap::max_mercator_latitude).y == Approx(1.0));
    // Points beyond the cut-off latitude are clamped to the edge instead of evaluating to infinity.
    CHECK(divingmap::to_world(0.0, 90.0).y == Approx(0.0).margin(1e-12));
}

TEST_CASE("投影和反投影互为逆运算") {
    for (const auto& [lon, lat] : {std::pair{174.76, -36.85}, {-173.98, -18.65}, {0.0, 0.0}, {-70.5, 60.25}}) {
        const auto back = divingmap::from_world(divingmap::to_world(lon, lat));
        CHECK(back.lon == Approx(lon));
        CHECK(back.lat == Approx(lat));
    }
}

TEST_CASE("坐标落在正确的格子里") {
    // Zoom level 0 has 8 cells per axis, each 45° of longitude wide.
    CHECK(cell_of(-180.0, 0.1, 0) == grid_cell{.x = 0, .y = 3});
    CHECK(cell_of(-0.1, -0.1, 0) == grid_cell{.x = 3, .y = 4});
    CHECK(cell_of(0.1, -0.1, 0) == grid_cell{.x = 4, .y = 4});
    // Longitude 180° E is assigned to the last cell instead of going out of range.
    CHECK(cell_of(180.0, 0.1, 0) == grid_cell{.x = 7, .y = 3});
    CHECK(cell_of(0.0, 89.0, 0).y == 0);
    CHECK(cell_of(0.0, -89.0, 0).y == 7);
}

TEST_CASE("同一个格子里的点合并，游记数和去过数累加") {
    const std::vector<test_point> points{
        {.id = 1, .lon = 174.70, .lat = -36.80, .post_count = 2, .visited = true},
        {.id = 2, .lon = 174.75, .lat = -36.85, .post_count = 3, .visited = false},
        {.id = 3, .lon = 174.80, .lat = -36.90, .post_count = 0, .visited = true},
        {.id = 4, .lon = -70.00, .lat = 20.00, .post_count = 7, .visited = false},
    };

    const auto result = cluster_by_grid(points, 3);

    REQUIRE(result.clusters.size() == 1);
    const auto& cluster = result.clusters[0];
    CHECK(cluster.point_count == 3);
    CHECK(cluster.post_count == 5);
    CHECK(cluster.visited_count == 2);
    CHECK(cluster.bounds == bounding_box{.west = 174.70, .south = -36.90, .east = 174.80, .north = -36.80});

    // The cluster circle is shown at the centroid of its members.
    CHECK(cluster.lon == Approx(174.75));
    CHECK(cluster.lat == Approx(-36.85));

    // A point that has a cell to itself is returned unchanged.
    REQUIRE(result.singles.size() == 1);
    CHECK(result.singles[0].id == 4);
    CHECK(result.singles[0].post_count == 7);
}

TEST_CASE("圈的位置跟着成员走，而不是固定在格子中心") {
    // Two groups of points, crowded into the north-west and the south-east corner of the same cell respectively.
    const std::vector<test_point> north_west{{.id = 1, .lon = 0.5, .lat = 40.0}, {.id = 2, .lon = 1.5, .lat = 39.0}};
    const std::vector<test_point> south_east{{.id = 3, .lon = 43.0, .lat = 2.0}, {.id = 4, .lon = 44.0, .lat = 1.0}};
    REQUIRE(cell_of(0.5, 40.0, 0) == cell_of(44.0, 1.0, 0));

    const auto first = cluster_by_grid(north_west, 0).clusters.at(0);
    const auto second = cluster_by_grid(south_east, 0).clusters.at(0);

    CHECK(first.lon == Approx(1.0));
    CHECK(first.lat == Approx(39.5));
    CHECK(second.lon == Approx(43.5));
    CHECK(second.lat == Approx(1.5));
}

TEST_CASE("放大后同一组点会散开") {
    const std::vector<test_point> points{
        {.id = 1, .lon = 174.70, .lat = -36.80},
        {.id = 2, .lon = 174.90, .lat = -36.60},
    };

    CHECK(cluster_by_grid(points, 3).clusters.size() == 1);
    CHECK(cluster_by_grid(points, 3).singles.empty());

    const auto zoomed = cluster_by_grid(points, 9);
    CHECK(zoomed.clusters.empty());
    CHECK(zoomed.singles.size() == 2);
}

TEST_CASE("达到最大聚合级别后不再聚合，即使坐标完全相同") {
    const std::vector<test_point> points{
        {.id = 1, .lon = 174.7, .lat = -36.8},
        {.id = 2, .lon = 174.7, .lat = -36.8},
    };

    CHECK(cluster_by_grid(points, divingmap::max_cluster_zoom - 1).clusters.size() == 1);

    const auto result = cluster_by_grid(points, divingmap::max_cluster_zoom);
    CHECK(result.clusters.empty());
    CHECK(result.singles.size() == 2);
}

TEST_CASE("180° 经线两侧的点不会被合并") {
    // The grid is aligned to -180°, so no cell straddles this line.
    const std::vector<test_point> points{
        {.id = 1, .lon = 179.99, .lat = -18.0},
        {.id = 2, .lon = -179.99, .lat = -18.0},
    };

    const auto result = cluster_by_grid(points, 0);

    CHECK(result.clusters.empty());
    CHECK(result.singles.size() == 2);
}

TEST_CASE("空输入和非 vector 的容器都能处理") {
    CHECK(cluster_by_grid(std::vector<test_point>{}, 5).clusters.empty());
    CHECK(cluster_by_grid(std::vector<test_point>{}, 5).singles.empty());

    // The algorithm only requires a forward_range, so a linked list works too.
    const std::list<test_point> points{
        {.id = 1, .lon = 10.0, .lat = 10.0, .post_count = 1},
        {.id = 2, .lon = 10.1, .lat = 10.1, .post_count = 1},
    };
    CHECK(cluster_by_grid(points, 2).clusters.at(0).post_count == 2);
}

TEST_CASE("聚合不丢点也不重复计数") {
    std::mt19937 random{12345};
    std::uniform_real_distribution<double> lon{-180.0, 180.0};
    std::uniform_real_distribution<double> lat{-90.0, 90.0};
    std::uniform_int_distribution<int> posts{0, 9};

    std::vector<test_point> points(100'000);
    std::int64_t total_posts = 0;
    std::int64_t total_visited = 0;
    for (int i = 0; auto& point : points) {
        point = test_point{.id = i++, .lon = lon(random), .lat = lat(random), .post_count = posts(random),
                      .visited = i % 3 == 0};
        total_posts += point.post_count;
        total_visited += point.visited ? 1 : 0;
    }

    for (const int zoom : {0, 4, 8, 11}) {
        INFO("zoom: " << zoom);
        const auto result = cluster_by_grid(points, zoom);

        std::int64_t count = static_cast<std::int64_t>(result.singles.size());
        std::int64_t post_sum = 0;
        std::int64_t visited_sum = 0;
        for (const auto& single : result.singles) {
            post_sum += single.post_count;
            visited_sum += single.visited ? 1 : 0;
        }
        for (const auto& cluster : result.clusters) {
            // A cell with only one point must not become a cluster.
            CHECK(cluster.point_count >= 2);
            count += cluster.point_count;
            post_sum += cluster.post_count;
            visited_sum += cluster.visited_count;
        }

        CHECK(count == static_cast<std::int64_t>(points.size()));
        CHECK(post_sum == total_posts);
        CHECK(visited_sum == total_visited);
        // There cannot be more clusters than there are cells.
        CHECK(static_cast<std::int64_t>(result.clusters.size()) <= cells_per_axis(zoom) * cells_per_axis(zoom));
    }
}

TEST_CASE("查询范围向外扩到格子边界") {
    // At zoom level 0 each cell is 45° of longitude wide.
    const bounding_box expanded = expand_to_grid(bounding_box{.west = 10, .south = -10, .east = 50, .north = 10}, 0);

    CHECK(expanded.west == Approx(0.0));
    CHECK(expanded.east == Approx(90.0));
    CHECK(expanded.south < -10);
    CHECK(expanded.north > 10);

    // After the expansion, the cells containing the four corners of the original rectangle are fully enclosed.
    CHECK(cell_of(expanded.west + 1e-9, expanded.north - 1e-9, 0) == cell_of(10, 10, 0));
    CHECK(cell_of(expanded.east - 1e-9, expanded.south + 1e-9, 0) == cell_of(50, -10, 0));
}

TEST_CASE("已经对齐或覆盖全球的范围保持在合法区间内") {
    const bounding_box world = expand_to_grid(bounding_box{.west = -180, .south = -90, .east = 180, .north = 90}, 5);

    CHECK(world == bounding_box{.west = -180, .south = -90, .east = 180, .north = 90});

    // Close to the poles the box extends all the way to the pole, so that points at latitudes beyond 85° are
    // found as well.
    CHECK(expand_to_grid(bounding_box{.west = 0, .south = 80, .east = 10, .north = 86}, 0).north == 90.0);
    CHECK(expand_to_grid(bounding_box{.west = 0, .south = -86, .east = 10, .north = -80}, 0).south == -90.0);
}

TEST_CASE("跨 180° 经线的范围扩展后仍然跨线，除非已经绕了一圈") {
    const bounding_box crossing = expand_to_grid(bounding_box{.west = 170, .south = -20, .east = -170, .north = -10}, 0);
    CHECK(crossing.crosses_antimeridian());
    CHECK(crossing.west == Approx(135.0));
    CHECK(crossing.east == Approx(-135.0));

    // The east and west ends expand into the same cell or into adjacent cells: together they cover the whole
    // globe.
    const bounding_box wrapped = expand_to_grid(bounding_box{.west = 10, .south = -20, .east = 5, .north = -10}, 0);
    CHECK_FALSE(wrapped.crosses_antimeridian());
    CHECK(wrapped.west == -180.0);
    CHECK(wrapped.east == 180.0);

    const bounding_box adjacent = expand_to_grid(bounding_box{.west = 50, .south = -20, .east = 40, .north = -10}, 0);
    CHECK(adjacent.west == -180.0);
    CHECK(adjacent.east == 180.0);
}

TEST_CASE("聚合圈序列化为带 point_count 的 GeoJSON") {
    const std::vector<test_point> points{
        {.id = 1, .lon = 174.70, .lat = -36.80, .post_count = 2, .visited = true},
        {.id = 2, .lon = 174.80, .lat = -36.90, .post_count = 3, .visited = false},
    };
    const auto cluster = cluster_by_grid(points, 3).clusters.at(0);

    const Json::Value feature = divingmap::to_feature(cluster);

    CHECK(feature["type"] == "Feature");
    CHECK(feature["geometry"]["type"] == "Point");
    CHECK(feature["geometry"]["coordinates"][0].asDouble() == Approx(cluster.lon));
    CHECK(feature["properties"]["point_count"].asInt64() == 2);
    CHECK(feature["properties"]["post_count"].asInt64() == 5);
    CHECK(feature["properties"]["visited_count"].asInt64() == 1);
    CHECK(feature["properties"]["west"].asDouble() == Approx(174.70));
    CHECK(feature["properties"]["north"].asDouble() == Approx(-36.80));
}
