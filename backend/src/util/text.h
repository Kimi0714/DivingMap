/**
 * @file text.h
 * @brief Small text helpers: trimming, UTF-8 code point counting and id parsing.
 */
#ifndef DIVINGMAP_UTIL_TEXT_H
#define DIVINGMAP_UTIL_TEXT_H

#include <algorithm>
#include <charconv>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <ranges>
#include <string_view>
#include <vector>

namespace divingmap {

/**
 * @brief Removes leading and trailing ASCII whitespace (space, tab, carriage return, line feed).
 * @param text Text to trim.
 * @return A view into `text` without the surrounding whitespace; empty when `text` is all whitespace.
 */
constexpr std::string_view trim(std::string_view text) noexcept {
    constexpr std::string_view whitespace = " \t\r\n";
    const auto first = text.find_first_not_of(whitespace);
    if (first == std::string_view::npos) {
        return {};
    }
    const auto last = text.find_last_not_of(whitespace);
    return text.substr(first, last - first + 1);
}

/**
 * @brief Counts the code points in a UTF-8 string.
 *
 * Every byte except continuation bytes of the form 10xxxxxx starts a code point, so counting the
 * non-continuation bytes gives the number of code points.
 *
 * @param utf8 UTF-8 encoded text. It is not validated.
 * @return Number of code points.
 */
constexpr std::size_t count_code_points(std::string_view utf8) noexcept {
    return static_cast<std::size_t>(
        std::ranges::count_if(utf8, [](unsigned char byte) { return (byte & 0xC0) != 0x80; }));
}

/**
 * @brief Parses an id taken from a URL path.
 *
 * The text must be a positive integer with no sign and no extra characters.
 *
 * @param text Text to parse.
 * @return The id on success. `std::nullopt` when the text is not a number, has extra characters, does
 *         not fit in 64 bits, or is not greater than 0.
 */
inline std::optional<std::int64_t> parse_positive_id(std::string_view text) {
    std::int64_t id{};
    const auto [end, ec] = std::from_chars(text.data(), text.data() + text.size(), id);
    if (ec != std::errc{} || end != text.data() + text.size() || id <= 0) {
        return std::nullopt;
    }
    return id;
}

/**
 * @brief Parses a comma-separated list of ids, for example "3,17,42".
 *
 * Each item is trimmed before parsing. Invalid items are skipped, and at most `max_count` ids are
 * taken. Such lists are only used as "avoid these if possible" hints, so missing a few does not affect
 * correctness and there is no reason to reject the whole request because of them.
 *
 * @param text Comma-separated list.
 * @param max_count Maximum number of ids to return; parsing stops once this many have been collected.
 * @return The valid ids in the order they appear.
 */
inline std::vector<std::int64_t> parse_id_list(std::string_view text, std::size_t max_count) {
    std::vector<std::int64_t> ids;
    for (const auto part : text | std::views::split(',')) {
        if (ids.size() == max_count) {
            break;
        }
        if (const auto id = parse_positive_id(trim(std::string_view{part.begin(), part.end()}))) {
            ids.push_back(*id);
        }
    }
    return ids;
}

static_assert(trim("  a b \n") == "a b");
static_assert(count_code_points("abc") == 3);

}  // namespace divingmap

#endif  // DIVINGMAP_UTIL_TEXT_H
