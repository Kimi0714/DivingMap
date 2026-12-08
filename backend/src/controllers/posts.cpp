/**
 * @file posts.cpp
 * @brief Handlers of the trip post, photo upload and discover endpoints.
 */
#include "controllers/posts.h"

#include <string>
#include <string_view>

#include <drogon/drogon.h>

#include "auth/current_user.h"
#include "http/responses.h"
#include "posts/post.h"
#include "posts/post_repository.h"
#include "sites/site.h"
#include "sites/site_repository.h"
#include "storage/object_storage.h"
#include "util/text.h"

namespace divingmap {

namespace {

/**
 * @brief Maximum number of trip posts returned for one dive site.
 */
constexpr std::size_t max_posts_per_site = 50;

/**
 * @brief Converts a trip post to the JSON sent to clients.
 *
 * Photos appear in the response as time-limited download URLs; the client neither gets nor needs to know
 * the object keys.
 *
 * @param post Post to convert.
 * @return The post as JSON, with a presigned download URL for every photo.
 */
Json::Value post_json(const trip_post& post) {
    return to_json(post, [](std::string_view key) { return get_object_storage().download_url(key); });
}

/**
 * @brief Handles POST /api/uploads/presign: prepares the upload of one photo.
 *
 * Request body: `{"content_type": "image/jpeg"}`. The response contains an object key and a time-limited
 * upload URL; the browser PUTs the file directly to that URL.
 *
 * @param request Incoming request; login is required.
 * @return 200 with `{"key": "...", "upload_url": "..."}`; 400 when `content_type` is missing, not a
 *         string or not a supported image type; 401 when the request is not authenticated.
 * @throws drogon::orm::DrogonDbException When the database query fails.
 */
drogon::Task<drogon::HttpResponsePtr> presign_upload(drogon::HttpRequestPtr request) {
    const auto user_id = co_await authenticate_existing_user(request);
    if (!user_id) {
        co_return unauthorized_response(user_id.error());
    }

    const auto body = request->getJsonObject();
    if (!body || !(*body)["content_type"].isString()) {
        co_return error_response(drogon::k400BadRequest, "content_type 必须是字符串");
    }
    const auto type = image_type_from_mime((*body)["content_type"].asString());
    if (!type) {
        co_return error_response(drogon::k400BadRequest, "只支持 JPEG、PNG 和 WebP 图片");
    }

    const std::string key = new_photo_key(*user_id, *type);

    Json::Value response;
    response["key"] = key;
    response["upload_url"] = get_object_storage().upload_url(key);
    co_return drogon::HttpResponse::newHttpJsonResponse(response);
}

/**
 * @brief Handles POST /api/posts: publishes a trip post.
 * @param request Incoming request with the post as JSON body; login is required.
 * @return 201 with the new post as JSON; 400 when the body is not JSON or fails validation; 401 when the
 *         request is not authenticated; 404 when the dive site does not exist; 500 when the post was
 *         saved but could not be read back.
 * @throws drogon::orm::DrogonDbException When a database statement fails.
 */
drogon::Task<drogon::HttpResponsePtr> create_post(drogon::HttpRequestPtr request) {
    const auto user_id = co_await authenticate_existing_user(request);
    if (!user_id) {
        co_return unauthorized_response(user_id.error());
    }

    const auto body = request->getJsonObject();
    if (!body) {
        co_return error_response(drogon::k400BadRequest, "请求体必须是 JSON");
    }
    auto draft = parse_new_post(*body, *user_id);
    if (!draft) {
        co_return error_response(drogon::k400BadRequest, draft.error());
    }

    const auto db = drogon::app().getDbClient();
    const auto post_id = co_await insert_post(db, std::move(*draft), *user_id);
    if (!post_id) {
        co_return error_response(drogon::k404NotFound, "潜点不存在");
    }

    // Query it again to get the fields produced by the database, such as the author's nickname and the
    // creation time.
    const auto post = co_await find_post(db, *post_id, *user_id);
    if (!post) {
        co_return error_response(drogon::k500InternalServerError, "游记已保存但读取失败");
    }

    auto response = drogon::HttpResponse::newHttpJsonResponse(post_json(*post));
    response->setStatusCode(drogon::k201Created);
    co_return response;
}

/**
 * @brief Handles GET /api/sites/{id}/posts: lists the trip posts of a dive site, newest first.
 * @param request Incoming request; login is optional and decides whether the viewer's private posts are
 *        included.
 * @param site_id_text The `{id}` path parameter.
 * @return 200 with `{"posts": [...]}`, at most @ref max_posts_per_site posts and an empty list for an
 *         invalid or unknown site id; 401 when an invalid token was sent.
 * @throws drogon::orm::DrogonDbException When the database query fails.
 */
drogon::Task<drogon::HttpResponsePtr> list_site_posts(drogon::HttpRequestPtr request, std::string site_id_text) {
    const auto viewer = authenticate_optional(request);
    if (!viewer) {
        co_return unauthorized_response(viewer.error());
    }

    Json::Value posts{Json::arrayValue};
    // A dive site with an invalid id certainly does not exist and therefore has no posts either, so
    // just return an empty list.
    if (const auto site_id = parse_positive_id(site_id_text)) {
        const auto found =
            co_await find_posts_of_site(drogon::app().getDbClient(), *site_id, *viewer, max_posts_per_site);
        for (const trip_post& post : found) {
            posts.append(post_json(post));
        }
    }

    Json::Value body;
    body["posts"] = std::move(posts);
    co_return drogon::HttpResponse::newHttpJsonResponse(body);
}

/// @name Discover
///
/// One "discover" request yields a few dive sites, each with a few of its newest trip posts.
/// @{

/// Number of dive sites returned by one discover request.
constexpr std::size_t discover_sites = 3;
/// Number of newest trip posts returned with each discovered site.
constexpr std::size_t discover_posts_per_site = 2;

/// Maximum number of already seen dive sites that a client may ask to avoid.
constexpr std::size_t max_discover_avoid = 60;

/**
 * @brief Handles GET /api/discover[?exclude=3,17,42]: suggests dive sites to explore.
 *
 * Returns a few random dive sites that the current user has not visited and that have public trip posts;
 * for anonymous access every site counts as not visited. `exclude` lists the sites that were just seen
 * and should be avoided this time; they may still appear again when there are not enough others.
 *
 * @param request Incoming request; login is optional.
 * @return 200 with `{"sites": [{"site": <GeoJSON Feature>, "posts": [...]}]}`, where `posts` holds only
 *         public posts; 401 when an invalid token was sent.
 * @throws drogon::orm::DrogonDbException When a database query fails.
 */
drogon::Task<drogon::HttpResponsePtr> discover(drogon::HttpRequestPtr request) {
    const auto viewer = authenticate_optional(request);
    if (!viewer) {
        co_return unauthorized_response(viewer.error());
    }

    const auto db = drogon::app().getDbClient();
    const auto sites = co_await find_random_unvisited_sites(
        db, *viewer, discover_sites, parse_id_list(request->getParameter("exclude"), max_discover_avoid));

    Json::Value entries{Json::arrayValue};
    for (const dive_site& site : sites) {
        // Take public posts only: passing nullopt views the site anonymously, so the user's own private
        // posts do not show up in "discover".
        const auto found = co_await find_posts_of_site(db, site.id, std::nullopt, discover_posts_per_site);

        Json::Value posts{Json::arrayValue};
        for (const trip_post& post : found) {
            posts.append(post_json(post));
        }

        Json::Value entry;
        entry["site"] = to_feature(site);
        entry["posts"] = std::move(posts);
        entries.append(std::move(entry));
    }

    Json::Value body;
    body["sites"] = std::move(entries);
    co_return drogon::HttpResponse::newHttpJsonResponse(body);
}

/// @}

/**
 * @brief Handles DELETE /api/posts/{id}: deletes one of the current user's trip posts.
 * @param request Incoming request; login is required.
 * @param post_id_text The `{id}` path parameter.
 * @return 200 with `{"deleted": true}`; 401 when the request is not authenticated; 404 when the id is
 *         invalid, the post does not exist or it belongs to somebody else.
 * @throws drogon::orm::DrogonDbException When a database statement fails.
 */
drogon::Task<drogon::HttpResponsePtr> remove_post(drogon::HttpRequestPtr request, std::string post_id_text) {
    const auto user_id = co_await authenticate_existing_user(request);
    if (!user_id) {
        co_return unauthorized_response(user_id.error());
    }

    const auto post_id = parse_positive_id(post_id_text);
    const bool deleted = post_id && co_await delete_post(drogon::app().getDbClient(), *post_id, *user_id);
    if (!deleted) {
        // Do not distinguish "does not exist" from "not yours", to avoid revealing the existence of
        // other people's private posts.
        co_return error_response(drogon::k404NotFound, "游记不存在");
    }

    Json::Value body;
    body["deleted"] = true;
    co_return drogon::HttpResponse::newHttpJsonResponse(body);
}

}  // namespace

/**
 * @brief Registers the routes POST /api/uploads/presign, POST /api/posts, GET /api/sites/{id}/posts,
 *        GET /api/discover and DELETE /api/posts/{id}.
 */
void register_post_routes() {
    drogon::app().registerHandler("/api/uploads/presign", &presign_upload, {drogon::Post});
    drogon::app().registerHandler("/api/posts", &create_post, {drogon::Post});
    drogon::app().registerHandler("/api/sites/{id}/posts", &list_site_posts, {drogon::Get});
    drogon::app().registerHandler("/api/discover", &discover, {drogon::Get});
    drogon::app().registerHandler("/api/posts/{id}", &remove_post, {drogon::Delete});
}

}  // namespace divingmap
