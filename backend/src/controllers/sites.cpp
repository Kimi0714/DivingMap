/**
 * @file sites.cpp
 * @brief Handlers of the dive site endpoints: listing, clustering, creation, visits and deletion.
 */
#include "controllers/sites.h"

#include <charconv>
#include <optional>
#include <string>
#include <string_view>

#include <drogon/drogon.h>

#include "auth/current_user.h"
#include "geo/bbox.h"
#include "geo/cluster.h"
#include "http/responses.h"
#include "sites/site.h"
#include "sites/site_repository.h"
#include "util/text.h"

namespace divingmap {

namespace {

/**
 * @brief Maximum number of dive sites returned by a single query.
 *
 * Prevents pulling back the whole table in one go when the view is very large.
 */
constexpr std::size_t max_sites_per_query = 2000;

/**
 * @brief Handles GET /api/sites?bbox=west,south,east,north: lists the dive sites inside a rectangle.
 * @param request Incoming request; login is optional.
 * @return 200 with a GeoJSON FeatureCollection of at most @ref max_sites_per_query sites; 400 when
 *         `bbox` is invalid; 401 when an invalid token was sent.
 * @throws drogon::orm::DrogonDbException When the database query fails.
 */
drogon::Task<drogon::HttpResponsePtr> list_sites(drogon::HttpRequestPtr request) {
    const auto bbox = parse_bbox(request->getParameter("bbox"));
    if (!bbox) {
        co_return error_response(drogon::k400BadRequest, bbox.error());
    }

    // Login is optional: anonymous users can view the map too, only `visited` is false for every site.
    const auto viewer = authenticate_optional(request);
    if (!viewer) {
        co_return unauthorized_response(viewer.error());
    }

    const auto sites = co_await find_sites_in_bbox(drogon::app().getDbClient(), *bbox, *viewer, max_sites_per_query);
    co_return drogon::HttpResponse::newHttpJsonResponse(to_feature_collection(sites));
}

/**
 * @brief Maximum number of dive sites read for clustering.
 *
 * Before clustering, all dive sites in range have to be read into memory; this is a safety limit against
 * reading too many at once.
 */
constexpr std::size_t max_sites_for_clustering = 200'000;

/**
 * @brief Parses the `zoom` query parameter.
 * @param text Text of the parameter.
 * @return The zoom level on success. `std::nullopt` when the text is not an integer or lies outside
 *         [@ref min_zoom, @ref max_zoom].
 */
std::optional<int> parse_zoom(std::string_view text) {
    int zoom{};
    const auto [end, ec] = std::from_chars(text.data(), text.data() + text.size(), zoom);
    if (ec != std::errc{} || end != text.data() + text.size() || zoom < min_zoom || zoom > max_zoom) {
        return std::nullopt;
    }
    return zoom;
}

/**
 * @brief Handles GET /api/sites/clusters?bbox=west,south,east,north&zoom=7[&mine=1]: lists the dive
 *        sites inside a rectangle, clustered for the given zoom level.
 *
 * With `mine=1` only the dive sites the current user has visited are counted, which requires login.
 * The returned FeatureCollection mixes two kinds of features: those with a `point_count` property are
 * cluster circles, the others are single dive sites.
 *
 * @param request Incoming request; login is optional unless `mine=1` is given.
 * @return 200 with a GeoJSON FeatureCollection; 400 when `bbox` or `zoom` is invalid; 401 when an
 *         invalid token was sent, or when `mine=1` is given without login.
 * @throws drogon::orm::DrogonDbException When the database query fails.
 */
drogon::Task<drogon::HttpResponsePtr> list_site_clusters(drogon::HttpRequestPtr request) {
    const auto bbox = parse_bbox(request->getParameter("bbox"));
    if (!bbox) {
        co_return error_response(drogon::k400BadRequest, bbox.error());
    }
    const auto zoom = parse_zoom(request->getParameter("zoom"));
    if (!zoom) {
        co_return error_response(drogon::k400BadRequest, "zoom 必须是 0 到 24 之间的整数");
    }
    const auto viewer = authenticate_optional(request);
    if (!viewer) {
        co_return unauthorized_response(viewer.error());
    }

    const bool mine_only = request->getParameter("mine") == "1";
    if (mine_only && !viewer->has_value()) {
        co_return error_response(drogon::k401Unauthorized, "登录后才能只看自己去过的潜点");
    }

    const auto sites =
        co_await find_sites_in_bbox(drogon::app().getDbClient(), expand_to_grid(*bbox, *zoom), *viewer,
                                    max_sites_for_clustering, mine_only ? site_filter::visited_only : site_filter::all);
    const auto result = cluster_by_grid(sites, *zoom);

    Json::Value collection = to_feature_collection(result.singles);
    for (const site_cluster& cluster : result.clusters) {
        collection["features"].append(to_feature(cluster));
    }
    co_return drogon::HttpResponse::newHttpJsonResponse(collection);
}

/**
 * @brief Handles POST /api/sites: creates a dive site.
 *
 * Request body: `{"name": "...", "lon": 174.7, "lat": -36.2, "country": "NZ"}`; `country` is optional.
 *
 * @param request Incoming request; login is required.
 * @return 201 with the new site as a GeoJSON Feature; 400 when the body is not JSON or fails
 *         validation; 401 when the request is not authenticated.
 * @throws drogon::orm::DrogonDbException When a database statement fails.
 */
drogon::Task<drogon::HttpResponsePtr> create_site(drogon::HttpRequestPtr request) {
    const auto user_id = co_await authenticate_existing_user(request);
    if (!user_id) {
        co_return unauthorized_response(user_id.error());
    }

    const auto body = request->getJsonObject();
    if (!body) {
        co_return error_response(drogon::k400BadRequest, "请求体必须是 JSON");
    }

    auto draft = parse_new_site(*body);
    if (!draft) {
        co_return error_response(drogon::k400BadRequest, draft.error());
    }

    const auto site = co_await insert_site(drogon::app().getDbClient(), std::move(*draft), *user_id);

    auto response = drogon::HttpResponse::newHttpJsonResponse(to_feature(site));
    response->setStatusCode(drogon::k201Created);
    co_return response;
}

/**
 * @brief Implementation shared by PUT and DELETE /api/sites/{id}/visit.
 * @param request Incoming request; login is required.
 * @param site_id_text The `{id}` path parameter.
 * @param visited `true` to set the "visited" mark, `false` to clear it.
 * @return 200 with `{"visited": <visited>}`; 401 when the request is not authenticated; 404 when the id
 *         is invalid or the site does not exist.
 * @throws drogon::orm::DrogonDbException When a database statement fails.
 */
drogon::Task<drogon::HttpResponsePtr> change_visit(drogon::HttpRequestPtr request, std::string site_id_text,
                                                   bool visited) {
    const auto user_id = co_await authenticate_existing_user(request);
    if (!user_id) {
        co_return unauthorized_response(user_id.error());
    }

    const auto site_id = parse_positive_id(site_id_text);
    const bool found =
        site_id && co_await set_visited(drogon::app().getDbClient(), *user_id, *site_id, visited);
    if (!found) {
        co_return error_response(drogon::k404NotFound, "潜点不存在");
    }

    Json::Value body;
    body["visited"] = visited;
    co_return drogon::HttpResponse::newHttpJsonResponse(body);
}

/**
 * @brief Handles PUT /api/sites/{id}/visit: marks a dive site as visited by the current user.
 * @param request Incoming request; login is required.
 * @param site_id The `{id}` path parameter.
 * @return The response of @ref change_visit with `visited` set to `true`.
 */
drogon::Task<drogon::HttpResponsePtr> mark_visited(drogon::HttpRequestPtr request, std::string site_id) {
    co_return co_await change_visit(std::move(request), std::move(site_id), true);
}

/**
 * @brief Handles DELETE /api/sites/{id}/visit: removes the current user's "visited" mark from a dive site.
 * @param request Incoming request; login is required.
 * @param site_id The `{id}` path parameter.
 * @return The response of @ref change_visit with `visited` set to `false`.
 */
drogon::Task<drogon::HttpResponsePtr> unmark_visited(drogon::HttpRequestPtr request, std::string site_id) {
    co_return co_await change_visit(std::move(request), std::move(site_id), false);
}

/**
 * @brief Handles DELETE /api/sites/{id}: deletes a dive site that the current user created and that
 *        nobody else has visited.
 * @param request Incoming request; login is required.
 * @param site_id_text The `{id}` path parameter.
 * @return 200 with `{"deleted": true}`; 401 when the request is not authenticated; 403 when the site was
 *         created by somebody else; 404 when the id is invalid or the site does not exist; 409 when
 *         somebody else has visited the site or written a trip post about it.
 * @throws drogon::orm::DrogonDbException When a database statement fails.
 */
drogon::Task<drogon::HttpResponsePtr> remove_site(drogon::HttpRequestPtr request, std::string site_id_text) {
    const auto user_id = co_await authenticate_existing_user(request);
    if (!user_id) {
        co_return unauthorized_response(user_id.error());
    }

    const auto site_id = parse_positive_id(site_id_text);
    const auto result = site_id ? co_await delete_site(drogon::app().getDbClient(), *site_id, *user_id)
                                : delete_site_result::not_found;
    switch (result) {
        case delete_site_result::deleted:
            break;
        case delete_site_result::not_found:
            co_return error_response(drogon::k404NotFound, "潜点不存在");
        case delete_site_result::not_creator:
            co_return error_response(drogon::k403Forbidden, "只能删除自己创建的潜点");
        case delete_site_result::used_by_others:
            // 409: the request itself is fine, but it conflicts with the current state of the resource.
            co_return error_response(drogon::k409Conflict, "已经有其他人去过这个潜点，不能删除");
    }

    Json::Value body;
    body["deleted"] = true;
    co_return drogon::HttpResponse::newHttpJsonResponse(body);
}

}  // namespace

/**
 * @brief Registers the routes GET and POST /api/sites, GET /api/sites/clusters, DELETE /api/sites/{id},
 *        and PUT and DELETE /api/sites/{id}/visit.
 */
void register_site_routes() {
    drogon::app().registerHandler("/api/sites", &list_sites, {drogon::Get});
    drogon::app().registerHandler("/api/sites", &create_site, {drogon::Post});
    drogon::app().registerHandler("/api/sites/clusters", &list_site_clusters, {drogon::Get});
    drogon::app().registerHandler("/api/sites/{id}", &remove_site, {drogon::Delete});
    drogon::app().registerHandler("/api/sites/{id}/visit", &mark_visited, {drogon::Put});
    drogon::app().registerHandler("/api/sites/{id}/visit", &unmark_visited, {drogon::Delete});
}

}  // namespace divingmap
