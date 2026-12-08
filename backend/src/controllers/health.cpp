/**
 * @file health.cpp
 * @brief Handler of the health check endpoint.
 */
#include "controllers/health.h"

#include <drogon/drogon.h>

#include "feature_flags.h"

namespace divingmap {

namespace {

/**
 * @brief Handles GET /api/health: reports the state of the backend and of the database.
 *
 * This is a coroutine handler: it does not occupy a worker thread while it is suspended in `co_await`,
 * yet it is written like synchronous code.
 *
 * The request parameter is unused.
 *
 * @return 200 with `{"status": "ok", "features": {"video": <bool>}, "db": "up", "postgis": "<version>"}`
 *         when the database answers; 503 with `status` "degraded" and `db` "down" when the query fails.
 */
drogon::Task<drogon::HttpResponsePtr> health(drogon::HttpRequestPtr /*request*/) {
    Json::Value body;
    body["status"] = "ok";
    // Which optional features are compiled into this backend. The frontend uses this to decide whether
    // to show the corresponding parts of the interface.
    body["features"]["video"] = video_enabled;

    try {
        const auto db = drogon::app().getDbClient();
        const auto rows = co_await db->execSqlCoro("select postgis_lib_version() as version");
        body["db"] = "up";
        body["postgis"] = rows[0]["version"].as<std::string>();
    } catch (const drogon::orm::DrogonDbException& error) {
        LOG_WARN << "database health check failed: " << error.base().what();
        body["status"] = "degraded";
        body["db"] = "down";
    }

    auto response = drogon::HttpResponse::newHttpJsonResponse(body);
    if (body["db"] == "down") {
        response->setStatusCode(drogon::k503ServiceUnavailable);
    }
    co_return response;
}

}  // namespace

/**
 * @brief Registers the route GET /api/health.
 */
void register_health_routes() {
    drogon::app().registerHandler("/api/health", &health, {drogon::Get});
}

}  // namespace divingmap
