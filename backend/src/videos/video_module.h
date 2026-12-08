/**
 * @file video_module.h
 * @brief The complete interface that the video module exposes to the main program.
 *
 * The whole `src/videos/` directory only takes part in the build when `scons video=1` is used; every place
 * in the main program that refers to this header is wrapped in `#ifdef DIVINGMAP_ENABLE_VIDEO`.
 *
 * HTTP endpoints provided by the module:
 *
 * - `POST /api/videos/presign` requests an upload URL; request body `{"content_type": "video/mp4"}`.
 * - `POST /api/videos` registers an uploaded file on one of the user's own posts; request body
 *   `{"post_id", "key"}`.
 * - `GET /api/videos/{id}` returns one video (the frontend polls it to follow the processing progress).
 * - `GET /api/sites/{id}/videos` returns the videos of all posts of a dive site.
 * - `DELETE /api/videos/{id}` deletes one of the user's own videos.
 */
#ifndef DIVINGMAP_VIDEOS_VIDEO_MODULE_H
#define DIVINGMAP_VIDEOS_VIDEO_MODULE_H

#include <string>

#include <tl/expected.hpp>

namespace divingmap {

/**
 * @brief Initializes the video module; call it before `drogon::app().run()`.
 *
 * Checks that ffmpeg and ffprobe can be run, registers the routes and arranges for the background
 * processing thread to start together with the service.
 *
 * @return Nothing on success. When the environment is not suitable (for example, ffmpeg is not installed),
 *         the reason as a message; the main program then refuses to start, because otherwise the videos
 *         users upload would stay in the "processing" state forever.
 */
tl::expected<void, std::string> init_video_module();

/**
 * @brief Shuts the video module down; call it after `run()` has returned.
 *
 * Stops a running ffmpeg and waits for the background thread to exit.
 */
void shutdown_video_module();

}  // namespace divingmap

#endif  // DIVINGMAP_VIDEOS_VIDEO_MODULE_H
