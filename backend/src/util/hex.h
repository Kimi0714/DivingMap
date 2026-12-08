/**
 * @file hex.h
 * @brief Hexadecimal encoding of byte sequences.
 */
#ifndef DIVINGMAP_UTIL_HEX_H
#define DIVINGMAP_UTIL_HEX_H

#include <iterator>
#include <span>
#include <string>

#include <fmt/format.h>

namespace divingmap {

/**
 * @brief Encodes a byte sequence as a lowercase hexadecimal string.
 * @param bytes Bytes to encode.
 * @return A string with two lowercase hexadecimal digits per input byte.
 */
inline std::string to_hex(std::span<const unsigned char> bytes) {
    std::string hex;
    hex.reserve(bytes.size() * 2);
    for (const unsigned char byte : bytes) {
        fmt::format_to(std::back_inserter(hex), "{:02x}", byte);
    }
    return hex;
}

}  // namespace divingmap

#endif  // DIVINGMAP_UTIL_HEX_H
