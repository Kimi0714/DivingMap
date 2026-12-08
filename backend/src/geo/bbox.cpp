/**
 * @file bbox.cpp
 * @brief Implementation of bounding box parsing.
 */
#include "geo/bbox.h"

#include <cmath>
#include <cstdlib>
#include <optional>
#include <ranges>
#include <vector>

#include <fmt/format.h>

namespace divingmap {

namespace {

/**
 * @brief Parses a floating-point number.
 *
 * Uses `strtod` because the standard library of Apple Clang does not support `std::from_chars` for
 * floating-point numbers yet.
 *
 * @param text Text to parse; it must consist of the number only.
 * @return The value on success. `std::nullopt` when the text is empty, starts with whitespace, has
 *         trailing characters, or the value is not finite.
 */
std::optional<double> parse_double(std::string_view text) {
    if (text.empty() || std::isspace(static_cast<unsigned char>(text.front()))) {
        return std::nullopt;
    }
    const std::string buffer{text};
    char* end = nullptr;
    const double value = std::strtod(buffer.c_str(), &end);
    if (end != buffer.c_str() + buffer.size() || !std::isfinite(value)) {
        return std::nullopt;
    }
    return value;
}

}  // namespace

/**
 * @brief Parses a query parameter of the form "west,south,east,north".
 * @param text Text of the parameter.
 * @return The box on success. An error message for the user when the text is not exactly four finite
 *         numbers, a longitude is outside [-180, 180], `south` is below -90 or `north` is above 90, or
 *         `south` is greater than `north`.
 */
tl::expected<bounding_box, std::string> parse_bbox(std::string_view text) {
    std::vector<double> numbers;
    for (const auto part : text | std::views::split(',')) {
        const auto value = parse_double(std::string_view{part.begin(), part.end()});
        if (!value) {
            return tl::unexpected(fmt::format("bbox 应为 west,south,east,north 四个数字: \"{}\"", text));
        }
        numbers.push_back(*value);
    }
    if (numbers.size() != 4) {
        return tl::unexpected(fmt::format("bbox 应为 west,south,east,north 四个数字: \"{}\"", text));
    }

    const bounding_box box{.west = numbers[0], .south = numbers[1], .east = numbers[2], .north = numbers[3]};

    if (box.west < -180.0 || box.west > 180.0 || box.east < -180.0 || box.east > 180.0) {
        return tl::unexpected(std::string{"bbox 的经度必须在 -180 到 180 之间"});
    }
    if (box.south < -90.0 || box.north > 90.0) {
        return tl::unexpected(std::string{"bbox 的纬度必须在 -90 到 90 之间"});
    }
    if (box.south > box.north) {
        return tl::unexpected(std::string{"bbox 的 south 不能大于 north"});
    }
    return box;
}

}  // namespace divingmap
