/**
 * @file bbox_test.cpp
 * @brief Unit tests for bounding boxes: parsing the bbox query parameter and splitting at the antimeridian.
 */
#include <catch2/catch_test_macros.hpp>

#include "geo/bbox.h"

using divingmap::bounding_box;
using divingmap::parse_bbox;
using divingmap::split_at_antimeridian;

TEST_CASE("解析合法的 bbox") {
    const auto box = parse_bbox("174.5,-37.1,175.25,-36.5");

    REQUIRE(box.has_value());
    CHECK(*box == bounding_box{.west = 174.5, .south = -37.1, .east = 175.25, .north = -36.5});
    CHECK_FALSE(box->crosses_antimeridian());
}

TEST_CASE("west 大于 east 表示跨越 180° 经线") {
    const auto box = parse_bbox("177,-20,-173,-15");

    REQUIRE(box.has_value());
    CHECK(box->crosses_antimeridian());
}

TEST_CASE("拒绝格式错误的 bbox") {
    for (const char* bad : {"", "1,2,3", "1,2,3,4,5", "a,b,c,d", "1,2,3,", "1, 2,3,4", "1,2,3,4x", "nan,0,1,1", "inf,0,1,1"}) {
        INFO("输入: " << bad);
        CHECK_FALSE(parse_bbox(bad).has_value());
    }
}

TEST_CASE("拒绝超出范围的 bbox") {
    CHECK_FALSE(parse_bbox("-181,0,10,10").has_value());
    CHECK_FALSE(parse_bbox("0,0,181,10").has_value());
    CHECK_FALSE(parse_bbox("0,-91,10,10").has_value());
    CHECK_FALSE(parse_bbox("0,0,10,91").has_value());
    CHECK_FALSE(parse_bbox("0,10,10,0").has_value());
}

TEST_CASE("不跨线的矩形拆分后两半相同") {
    const bounding_box box{.west = 170, .south = -40, .east = 178, .north = -30};

    const auto [first, second] = split_at_antimeridian(box);

    CHECK(first == box);
    CHECK(second == box);
}

TEST_CASE("跨线的矩形拆成东西两半") {
    const auto [east_half, west_half] = split_at_antimeridian(bounding_box{.west = 177, .south = -20, .east = -173, .north = -15});

    CHECK(east_half == bounding_box{.west = 177, .south = -20, .east = 180, .north = -15});
    CHECK(west_half == bounding_box{.west = -180, .south = -20, .east = -173, .north = -15});
}

// split_at_antimeridian is constexpr, so it can be verified at compile time already.
static_assert(split_at_antimeridian(bounding_box{.west = 179, .south = 0, .east = -179, .north = 1})[1].west == -180.0);
