/**
 * @file bbox.h
 * @brief Longitude/latitude bounding boxes and parsing of the `bbox` query parameter.
 */
#ifndef DIVINGMAP_GEO_BBOX_H
#define DIVINGMAP_GEO_BBOX_H

#include <array>
#include <string>
#include <string_view>

#include <tl/expected.hpp>

namespace divingmap {

/**
 * @brief A longitude/latitude rectangle, in degrees.
 *
 * `west > east` means that the rectangle crosses the 180° meridian (for example from Fiji to Tonga:
 * west = 177, east = -173).
 */
struct bounding_box {
    double west{};   ///< Longitude of the western edge.
    double south{};  ///< Latitude of the southern edge.
    double east{};   ///< Longitude of the eastern edge.
    double north{};  ///< Latitude of the northern edge.

    /**
     * @brief Tells whether the rectangle crosses the 180° meridian.
     * @return `true` when `west > east`.
     */
    [[nodiscard]] constexpr bool crosses_antimeridian() const noexcept { return west > east; }

    /// Member-wise equality.
    friend constexpr bool operator==(const bounding_box&, const bounding_box&) = default;
};

/**
 * @brief Parses a query parameter of the form "west,south,east,north".
 * @param text Text of the parameter.
 * @return The box on success. An error message for the user when the text is not exactly four finite
 *         numbers, a longitude is outside [-180, 180], `south` is below -90 or `north` is above 90, or
 *         `south` is greater than `north`.
 */
tl::expected<bounding_box, std::string> parse_bbox(std::string_view text);

/**
 * @brief Splits a rectangle that crosses the 180° meridian into its eastern and western halves.
 *
 * A PostGIS rectangle cannot cross the 180° meridian, so a crossing rectangle is split in two. When
 * the rectangle does not cross it, both elements are the same, so the caller can pass both to SQL
 * unconditionally.
 *
 * @param box Rectangle to split.
 * @return For a crossing rectangle, the part from `west` to 180° followed by the part from -180° to
 *         `east`; otherwise two copies of `box`.
 */
constexpr std::array<bounding_box, 2> split_at_antimeridian(const bounding_box& box) noexcept {
    if (!box.crosses_antimeridian()) {
        return {box, box};
    }
    return {
        bounding_box{.west = box.west, .south = box.south, .east = 180.0, .north = box.north},
        bounding_box{.west = -180.0, .south = box.south, .east = box.east, .north = box.north},
    };
}

}  // namespace divingmap

#endif  // DIVINGMAP_GEO_BBOX_H
