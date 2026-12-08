/**
 * @file video_module.cpp
 * @brief HTTP handlers of the video module, and its start-up and shutdown.
 */
#include "videos/video_module.h"

#include <atomic>
#include <chrono>
#include <cstdlib>
#include <memory>
#include <optional>
#include <string_view>
#include <utility>
#include <vector>

#include <drogon/drogon.h>
#include <fmt/format.h>

#include "auth/current_user.h"
#include "http/responses.h"
#include "storage/object_storage.h"
#include "util/text.h"
#include "videos/process.h"
#include "videos/video.h"
#include "videos/video_repository.h"
#include "videos/video_worker.h"

namespace divingmap {

namespace {

/** @brief Time limit of the `-version` run that checks whether a tool is usable. */
constexpr std::chrono::seconds version_check_timeout{10};

/**
 * @brief Returns the slot that owns the module's background worker.
 *
 * @return A reference to the owning pointer; it is null before init_video_module() and after
 *         shutdown_video_module().
 */
std::unique_ptr<video_worker>& worker_slot() {
    static std::unique_ptr<video_worker> slot;
    return slot;
}

/**
 * @brief Serializes a video for the client, signing object keys as download URLs of the object storage.
 *
 * @param video Video to serialize.
 * @return The JSON object produced by to_json().
 */
Json::Value video_json(const post_video& video) {
    return to_json(video, [](std::string_view key) { return get_object_storage().download_url(key); });
}

/**
 * @brief Handles `POST /api/videos/presign` with the body `{"content_type": "video/mp4"}`.
 *
 * Works as for photos: it returns an object key and a time-limited upload URL, and the browser PUTs the
 * file directly to that URL.
 *
 * @param request The HTTP request.
 * @return 200 with `key`, `upload_url`, `max_bytes` and `max_duration_seconds`; 401 when the user is not
 *         authenticated; 400 when `content_type` is missing, not a string or not a supported video type.
 */
drogon::Task<drogon::HttpResponsePtr> presign_video_upload(drogon::HttpRequestPtr request) {
    const auto user_id = co_await authenticate_existing_user(request);
    if (!user_id) {
        co_return unauthorized_response(user_id.error());
    }

    const auto body = request->getJsonObject();
    if (!body || !(*body)["content_type"].isString()) {
        co_return error_response(drogon::k400BadRequest, "content_type 必须是字符串");
    }
    const auto type = video_type_from_mime((*body)["content_type"].asString());
    if (!type) {
        co_return error_response(drogon::k400BadRequest, "只支持 MP4、MOV 和 WebM 视频");
    }

    const std::string key = new_video_key(*user_id, *type);

    Json::Value response;
    response["key"] = key;
    response["upload_url"] = get_object_storage().upload_url(key);
    // Tell the frontend what the limits are, so that it can warn before uploading instead of waiting for
    // processing to fail. The real check is done during processing.
    response["max_bytes"] = static_cast<Json::Int64>(max_video_bytes);
    response["max_duration_seconds"] = static_cast<Json::Int64>(max_video_duration.count());
    co_return drogon::HttpResponse::newHttpJsonResponse(response);
}

/**
 * @brief Handles `POST /api/videos` with a body such as `{"post_id": 12, "key": "videos/7/<name>.mp4"}`.
 *
 * Registers an uploaded file as a video of one of the user's own posts and wakes the background worker.
 *
 * @param request The HTTP request.
 * @return 201 with the video as JSON; 401 when the user is not authenticated; 400 when the body is not
 *         JSON, `post_id` is not a positive integer or `key` is not a video key of this user; 404 when the
 *         post does not exist or belongs to someone else; 409 when the post already has the maximum number
 *         of videos or the file is already registered.
 */
drogon::Task<drogon::HttpResponsePtr> create_video(drogon::HttpRequestPtr request) {
    const auto user_id = co_await authenticate_existing_user(request);
    if (!user_id) {
        co_return unauthorized_response(user_id.error());
    }

    const auto body = request->getJsonObject();
    if (!body) {
        co_return error_response(drogon::k400BadRequest, "请求体必须是 JSON");
    }
    const Json::Value& post_id = (*body)["post_id"];
    if (!post_id.isInt64() || post_id.asInt64() <= 0) {
        co_return error_response(drogon::k400BadRequest, "post_id 必须是正整数");
    }
    const Json::Value& key = (*body)["key"];
    if (!key.isString() || !is_video_key_of(key.asString(), *user_id)) {
        co_return error_response(drogon::k400BadRequest, "key 不是你上传的视频");
    }

    const auto video = co_await attach_video(drogon::app().getDbClient(), post_id.asInt64(), *user_id, key.asString());
    if (!video) {
        switch (video.error()) {
            case attach_video_error::post_not_found:
                // "Does not exist" and "is not yours" are not distinguished, to avoid revealing the
                // existence of other people's private posts.
                co_return error_response(drogon::k404NotFound, "游记不存在");
            case attach_video_error::too_many_videos:
                co_return error_response(drogon::k409Conflict,
                                         fmt::format("每篇游记最多 {} 个视频", max_videos_per_post));
            case attach_video_error::already_attached:
                co_return error_response(drogon::k409Conflict, "这个视频已经添加过了");
        }
    }

    if (const auto& worker = worker_slot()) {
        worker->wake();
    }

    auto response = drogon::HttpResponse::newHttpJsonResponse(video_json(*video));
    response->setStatusCode(drogon::k201Created);
    co_return response;
}

/**
 * @brief Handles `GET /api/videos/{id}`.
 *
 * @param request       The HTTP request.
 * @param video_id_text The `{id}` path parameter.
 * @return 200 with the video as JSON; 401 when optional authentication reports an error; 404 when the id is
 *         not a positive integer, the video does not exist or the viewer may not see it.
 */
drogon::Task<drogon::HttpResponsePtr> get_video(drogon::HttpRequestPtr request, std::string video_id_text) {
    const auto viewer = authenticate_optional(request);
    if (!viewer) {
        co_return unauthorized_response(viewer.error());
    }

    const auto video_id = parse_positive_id(video_id_text);
    if (!video_id) {
        co_return error_response(drogon::k404NotFound, "视频不存在");
    }
    const auto video = co_await find_video(drogon::app().getDbClient(), *video_id, *viewer);
    if (!video) {
        co_return error_response(drogon::k404NotFound, "视频不存在");
    }
    co_return drogon::HttpResponse::newHttpJsonResponse(video_json(*video));
}

/**
 * @brief Handles `GET /api/sites/{id}/videos`.
 *
 * @param request      The HTTP request.
 * @param site_id_text The `{id}` path parameter.
 * @return 200 with `{"videos": [...]}` holding the videos of the site's posts that the viewer may see (an
 *         empty array when the id is not a positive integer); 401 when optional authentication reports an
 *         error.
 */
drogon::Task<drogon::HttpResponsePtr> list_site_videos(drogon::HttpRequestPtr request, std::string site_id_text) {
    const auto viewer = authenticate_optional(request);
    if (!viewer) {
        co_return unauthorized_response(viewer.error());
    }

    Json::Value videos{Json::arrayValue};
    // Same as the post list: a dive site with an invalid id certainly does not exist, so an empty list is
    // returned.
    if (const auto site_id = parse_positive_id(site_id_text)) {
        const auto found = co_await find_videos_of_site(drogon::app().getDbClient(), *site_id, *viewer);
        for (const post_video& video : found) {
            videos.append(video_json(video));
        }
    }

    Json::Value body;
    body["videos"] = std::move(videos);
    co_return drogon::HttpResponse::newHttpJsonResponse(body);
}

/**
 * @brief Handles `DELETE /api/videos/{id}`.
 *
 * @param request       The HTTP request.
 * @param video_id_text The `{id}` path parameter.
 * @return 200 with `{"deleted": true}`; 401 when the user is not authenticated; 404 when the id is not a
 *         positive integer, the video does not exist or it is not the user's own.
 */
drogon::Task<drogon::HttpResponsePtr> remove_video(drogon::HttpRequestPtr request, std::string video_id_text) {
    const auto user_id = co_await authenticate_existing_user(request);
    if (!user_id) {
        co_return unauthorized_response(user_id.error());
    }

    const auto video_id = parse_positive_id(video_id_text);
    const bool deleted = video_id && co_await delete_video(drogon::app().getDbClient(), *video_id, *user_id);
    if (!deleted) {
        co_return error_response(drogon::k404NotFound, "视频不存在");
    }

    Json::Value body;
    body["deleted"] = true;
    co_return drogon::HttpResponse::newHttpJsonResponse(body);
}

/**
 * @brief Reads an environment variable with a fallback.
 *
 * @param name     Name of the environment variable.
 * @param fallback Value to use when the variable is not set or is empty.
 * @return The variable's value, or `fallback`.
 */
std::string env_or(const char* name, std::string fallback) {
    const char* value = std::getenv(name);
    return value != nullptr && *value != '\0' ? std::string{value} : std::move(fallback);
}

/**
 * @brief Runs `<program> -version` to confirm that the program is installed and can be executed.
 *
 * @param program  Name or path of the program.
 * @param variable Name of the environment variable that can point to the program; only used in the message.
 * @return Nothing on success; otherwise a message that explains how to install ffmpeg or how to set
 *         `variable`.
 */
tl::expected<void, std::string> check_tool(const std::string& program, std::string_view variable) {
    const std::atomic<bool> never_cancel{false};
    const process_result result = run_process({program, "-version"}, version_check_timeout, never_cancel);
    if (!result.succeeded()) {
        return tl::unexpected(fmt::format("the video module needs {0}, but \"{0}\" cannot be run. Install ffmpeg "
                                          "(macOS: brew install ffmpeg) or set {1} to its location",
                                          program, variable));
    }
    return {};
}

}  // namespace

/**
 * @brief Checks the tools, registers the routes and schedules the start of the background worker.
 *
 * The tool locations come from the environment variables `FFMPEG_PATH` and `FFPROBE_PATH`, falling back to
 * `ffmpeg` and `ffprobe`.
 *
 * @return Nothing on success; the message of check_tool() when ffmpeg or ffprobe cannot be run, in which
 *         case no route is registered and no worker is created.
 */
tl::expected<void, std::string> init_video_module() {
    video_tools tools{
        .ffmpeg = env_or("FFMPEG_PATH", "ffmpeg"),
        .ffprobe = env_or("FFPROBE_PATH", "ffprobe"),
    };
    if (const auto ok = check_tool(tools.ffmpeg, "FFMPEG_PATH"); !ok) {
        return ok;
    }
    if (const auto ok = check_tool(tools.ffprobe, "FFPROBE_PATH"); !ok) {
        return ok;
    }

    auto& app = drogon::app();
    app.registerHandler("/api/videos/presign", &presign_video_upload, {drogon::Post});
    app.registerHandler("/api/videos", &create_video, {drogon::Post});
    app.registerHandler("/api/videos/{id}", &get_video, {drogon::Get});
    app.registerHandler("/api/sites/{id}/videos", &list_site_videos, {drogon::Get});
    app.registerHandler("/api/videos/{id}", &remove_video, {drogon::Delete});

    worker_slot() = std::make_unique<video_worker>(std::move(tools));
    // The database connections are only established once Drogon starts running, so the thread is started
    // after that.
    app.registerBeginningAdvice([] {
        if (const auto& worker = worker_slot()) {
            worker->start();
        }
    });
    return {};
}

/**
 * @brief Stops the background worker and destroys it; does nothing when the module was never initialized.
 */
void shutdown_video_module() {
    if (auto& worker = worker_slot()) {
        worker->stop();
        worker.reset();
    }
}

}  // namespace divingmap
