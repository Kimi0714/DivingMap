/**
 * @file text_test.cpp
 * @brief Unit tests for parse_id_list, the parser for comma-separated id lists.
 */
#include <catch2/catch_test_macros.hpp>

#include <cstdint>
#include <vector>

#include "util/text.h"

using divingmap::parse_id_list;

TEST_CASE("解析 id 列表") {
    REQUIRE(parse_id_list("3,17,42", 10) == std::vector<std::int64_t>{3, 17, 42});
    REQUIRE(parse_id_list(" 3 , 17 ", 10) == std::vector<std::int64_t>{3, 17});
}

TEST_CASE("id 列表为空") {
    REQUIRE(parse_id_list("", 10).empty());
    REQUIRE(parse_id_list(",,", 10).empty());
}

TEST_CASE("id 列表里不合法的项被跳过") {
    REQUIRE(parse_id_list("1,abc,-2,0,3x,4", 10) == std::vector<std::int64_t>{1, 4});
}

TEST_CASE("id 列表超过上限时只取前面的") {
    REQUIRE(parse_id_list("1,2,3,4", 2) == std::vector<std::int64_t>{1, 2});
}
