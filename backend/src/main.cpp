/**
 * @file main.cpp
 * @brief Entry point of the DivingMap backend.
 *
 * Loads the configuration, initializes the process-wide services, registers the HTTP routes and runs the
 * Drogon event loop.
 */
#include <cstddef>
#include <cstdlib>

#include <drogon/drogon.h>
#include <fmt/core.h>

#include "auth/current_user.h"
#include "auth/password.h"
#include "config.h"
#include "controllers/auth.h"
#include "controllers/health.h"
#include "controllers/posts.h"
#include "controllers/sites.h"
#include "feature_flags.h"
#include "storage/object_storage.h"

// Optional modules: their headers and start-up code are only compiled in when the corresponding build
// switch is turned on.
#ifdef DIVINGMAP_ENABLE_VIDEO
#include "videos/video_module.h"
#endif

namespace {

/**
 * @brief Length, in bytes, of the temporary secret generated when JWT_SECRET is not configured.
 */
constexpr std::size_t random_secret_bytes = 32;

}  // namespace

/**
 * @brief Starts the backend and blocks until the server stops.
 *
 * Reads the configuration from the environment, adds the PostgreSQL client, initializes the token
 * service (with a random secret when JWT_SECRET is not set) and the object storage, registers all
 * routes, starts the video module when it is compiled in, and runs the HTTP server.
 *
 * @return `EXIT_SUCCESS` after the server has stopped; `EXIT_FAILURE` when the configuration is invalid
 *         or the video module fails to start.
 */
int main() {
    const auto config = divingmap::load_config_from_env();
    if (!config) {
        fmt::print(stderr, "configuration error: {}\n", config.error());
        return EXIT_FAILURE;
    }

    auto& app = drogon::app();

    app.addDbClient(drogon::orm::PostgresConfig{
        .host = config->db.host,
        .port = config->db.port,
        .databaseName = config->db.name,
        .username = config->db.user,
        .password = config->db.password,
        .connectionNumber = config->db.connections,
        .name = "default",
        .isFast = false,
        .characterSet = "utf8",
        .timeout = 10.0,
        .autoBatch = false,
        .connectOptions = {},
    });

    if (!config->jwt_secret) {
        fmt::print(stderr, "warning: JWT_SECRET is not set; using a random key for this run, so signed-in users must sign in again "
                           "after a restart\n");
    }
    divingmap::init_token_service(divingmap::token_service{config->jwt_secret.value_or(divingmap::random_hex(random_secret_bytes))});

    divingmap::init_object_storage(divingmap::object_storage{config->storage});

    divingmap::register_health_routes();
    divingmap::register_auth_routes();
    divingmap::register_site_routes();
    divingmap::register_post_routes();

#ifdef DIVINGMAP_ENABLE_VIDEO
    if (const auto started = divingmap::init_video_module(); !started) {
        fmt::print(stderr, "{}\n", started.error());
        return EXIT_FAILURE;
    }
#endif

    fmt::print("DivingMap backend listening on http://{}:{} (video module: {})\n", config->listen_host, config->listen_port,
               divingmap::video_enabled ? "enabled" : "not compiled in");
    app.addListener(config->listen_host, config->listen_port).run();

#ifdef DIVINGMAP_ENABLE_VIDEO
    divingmap::shutdown_video_module();
#endif
    return EXIT_SUCCESS;
}
