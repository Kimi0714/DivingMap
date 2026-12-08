/**
 * @file config.h
 * @brief Application configuration structures and the loader that fills them from environment variables.
 *
 * Every setting has a default that matches the services defined in docker-compose.yml, so the backend
 * starts without any environment variable set. The loader is a template over the lookup function so
 * that tests can supply their own variables without touching the real process environment.
 */
#ifndef DIVINGMAP_CONFIG_H
#define DIVINGMAP_CONFIG_H

#include <charconv>
#include <concepts>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>

#include <fmt/format.h>
#include <tl/expected.hpp>

namespace divingmap {

/**
 * @brief Connection settings for the PostgreSQL database.
 */
struct db_config {
    std::string host = "127.0.0.1";       ///< Database server host name or address (DB_HOST).
    std::uint16_t port = 5432;            ///< Database server TCP port (DB_PORT).
    std::string name = "divingmap";       ///< Database name (DB_NAME).
    std::string user = "divingmap";       ///< Database user name (DB_USER).
    std::string password = "divingmap";   ///< Database password (DB_PASSWORD).
    std::size_t connections = 4;          ///< Size of the client connection pool; not read from the environment.
};

/**
 * @brief Settings for the S3-compatible object storage.
 *
 * The defaults match the `storage` service in docker-compose.yml.
 */
struct storage_config {
    /// Base URL of the storage service (S3_ENDPOINT). The browser must be able to reach this address
    /// too, because presigned URLs are handed to the browser.
    std::string endpoint = "http://localhost:9000";
    std::string region = "us-east-1";               ///< Region name used in request signatures (S3_REGION).
    std::string bucket = "divingmap";               ///< Bucket that holds all objects (S3_BUCKET).
    std::string access_key = "divingmap";           ///< Access key id (S3_ACCESS_KEY).
    std::string secret_key = "divingmap-secret";    ///< Secret access key (S3_SECRET_KEY).
};

/**
 * @brief Complete configuration of the backend process.
 */
struct app_config {
    std::string listen_host = "0.0.0.0";   ///< Address the HTTP server binds to (LISTEN_HOST).
    std::uint16_t listen_port = 8080;      ///< Port the HTTP server listens on (PORT).
    db_config db;                          ///< Database connection settings.
    storage_config storage;                ///< Object storage settings.
    /// Secret used to sign login tokens (JWT_SECRET). When it is not set, a random one is generated on
    /// every start, which means everybody has to log in again after a restart.
    std::optional<std::string> jwt_secret;
};

/**
 * @brief Minimum accepted length of JWT_SECRET, in characters.
 */
inline constexpr std::size_t min_jwt_secret_length = 32;

/**
 * @brief A source of environment variables.
 *
 * Any callable that takes a variable name and returns an optional string qualifies. This lets a test
 * pass a lambda that looks names up in a map instead of modifying the real process environment.
 *
 * @tparam F Callable type; `f(std::string_view)` must be convertible to `std::optional<std::string>`.
 */
template <typename F>
concept env_lookup = requires(F f, std::string_view key) {
    { f(key) } -> std::convertible_to<std::optional<std::string>>;
};

namespace detail {

/**
 * @brief Parses a TCP port number.
 *
 * @param key Name of the variable the text came from; used only in the error message.
 * @param text Text to parse. It must consist of a decimal number only, with no trailing characters.
 * @return The port on success. An error message when the text is not a number, has trailing characters,
 *         does not fit in 16 bits, or is 0.
 */
inline tl::expected<std::uint16_t, std::string> parse_port(std::string_view key, std::string_view text) {
    std::uint16_t value{};
    const auto* end = text.data() + text.size();
    // from_chars takes the end of the range explicitly; no terminating null character is needed.
    // NOLINTNEXTLINE(bugprone-suspicious-stringview-data-usage)
    const auto [ptr, ec] = std::from_chars(text.data(), end, value);
    if (ec != std::errc{} || ptr != end || value == 0) {
        return tl::unexpected(fmt::format("{} is not a valid port number: \"{}\"", key, text));
    }
    return value;
}

}  // namespace detail

/**
 * @brief Builds the configuration from environment variables.
 *
 * Variables that are absent keep the defaults declared in the structures above (which match
 * docker-compose.yml). Variables read: LISTEN_HOST, PORT, DB_HOST, DB_PORT, DB_NAME, DB_USER,
 * DB_PASSWORD, S3_ENDPOINT, S3_REGION, S3_BUCKET, S3_ACCESS_KEY, S3_SECRET_KEY and JWT_SECRET.
 *
 * Trailing slashes are removed from the storage endpoint before it is validated.
 *
 * @tparam F Type of the lookup callable; see @ref env_lookup.
 * @param lookup Returns the value of a variable, or `std::nullopt` when it is not set.
 * @return The configuration on success. An error message when S3_ENDPOINT is not an http(s) address
 *         without a path, when JWT_SECRET is shorter than @ref min_jwt_secret_length, or when PORT or
 *         DB_PORT is not a valid port number.
 */
template <env_lookup F>
tl::expected<app_config, std::string> load_config(const F& lookup) {
    app_config config;

    const auto assign = [&](std::string_view key, std::string& target) {
        if (std::optional<std::string> value = lookup(key)) {
            target = std::move(*value);
        }
    };
    const auto assign_port = [&](std::string_view key, std::uint16_t& target) -> tl::expected<void, std::string> {
        if (std::optional<std::string> value = lookup(key)) {
            auto port = detail::parse_port(key, *value);
            if (!port) {
                return tl::unexpected(std::move(port.error()));
            }
            target = *port;
        }
        return {};
    };

    assign("LISTEN_HOST", config.listen_host);
    assign("DB_HOST", config.db.host);
    assign("DB_NAME", config.db.name);
    assign("DB_USER", config.db.user);
    assign("DB_PASSWORD", config.db.password);

    assign("S3_ENDPOINT", config.storage.endpoint);
    assign("S3_REGION", config.storage.region);
    assign("S3_BUCKET", config.storage.bucket);
    assign("S3_ACCESS_KEY", config.storage.access_key);
    assign("S3_SECRET_KEY", config.storage.secret_key);

    // Strip trailing slashes and require an http(s) address without a path; building URLs and computing
    // signatures later both rely on this.
    while (config.storage.endpoint.ends_with('/')) {
        config.storage.endpoint.pop_back();
    }
    const std::string_view endpoint = config.storage.endpoint;
    constexpr std::string_view http = "http://";
    constexpr std::string_view https = "https://";
    const std::string_view host = endpoint.starts_with(http)    ? endpoint.substr(http.size())
                                  : endpoint.starts_with(https) ? endpoint.substr(https.size())
                                                                : std::string_view{};
    if (host.empty() || host.find('/') != std::string_view::npos) {
        return tl::unexpected(fmt::format("S3_ENDPOINT must look like http://host:port: \"{}\"", endpoint));
    }

    if (std::optional<std::string> secret = lookup("JWT_SECRET")) {
        if (secret->size() < min_jwt_secret_length) {
            return tl::unexpected(fmt::format("JWT_SECRET needs at least {} characters", min_jwt_secret_length));
        }
        config.jwt_secret = std::move(*secret);
    }

    return assign_port("PORT", config.listen_port)
        .and_then([&] { return assign_port("DB_PORT", config.db.port); })
        .map([&] { return std::move(config); });
}

/**
 * @brief Builds the configuration from the real process environment.
 *
 * A variable that is set to the empty string is treated as not set.
 *
 * @return The configuration on success, or an error message; see @ref load_config.
 */
tl::expected<app_config, std::string> load_config_from_env();

}  // namespace divingmap

#endif  // DIVINGMAP_CONFIG_H
