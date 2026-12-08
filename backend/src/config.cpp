/**
 * @file config.cpp
 * @brief Loads the application configuration from the process environment.
 */
#include "config.h"

#include <cstdlib>

namespace divingmap {

/**
 * @brief Builds the configuration from the real process environment.
 *
 * Calls @ref load_config with a lookup based on `std::getenv`. A variable that is set to the empty
 * string is treated as not set.
 *
 * @return The configuration on success, or an error message; see @ref load_config.
 */
tl::expected<app_config, std::string> load_config_from_env() {
    return load_config([](std::string_view key) -> std::optional<std::string> {
        const char* value = std::getenv(std::string{key}.c_str());
        if (value == nullptr || *value == '\0') {
            return std::nullopt;
        }
        return std::string{value};
    });
}

}  // namespace divingmap
