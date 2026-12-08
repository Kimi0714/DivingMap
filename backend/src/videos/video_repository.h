/**
 * @file video_repository.h
 * @brief Database access for the `videos` table.
 *
 * The functions come in two groups: coroutines used by the request handlers, and synchronous functions used
 * by the background worker thread. The `videos` table also serves as the processing queue.
 */
#ifndef DIVINGMAP_VIDEOS_VIDEO_REPOSITORY_H
#define DIVINGMAP_VIDEOS_VIDEO_REPOSITORY_H

#include <chrono>
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

#include <drogon/orm/DbClient.h>
#include <drogon/utils/coroutine.h>

#include "videos/video.h"

namespace divingmap {

/// @name Request handling (coroutines)
/// @{

/** @brief Reasons why attach_video() can refuse to register a video. */
enum class attach_video_error {
    post_not_found,    ///< The post does not exist, or it does not belong to this user.
    too_many_videos,   ///< The post already has the maximum number of videos.
    already_attached,  ///< This file has already been registered.
};

/**
 * @brief Registers an already uploaded file as a video of a post, in the "pending" state.
 *
 * Only the author of the post can do this.
 *
 * @param db         Database client.
 * @param post_id    Post the video is attached to.
 * @param author_id  User making the request; must be the author of the post.
 * @param source_key Object key of the uploaded file.
 * @return The new video (only `id` and `post_id` are filled in; the status is `pending`) on success,
 *         otherwise an attach_video_error telling why nothing was inserted.
 * @throws drogon::orm::DrogonDbException when the query fails.
 */
drogon::Task<tl::expected<post_video, attach_video_error>> attach_video(drogon::orm::DbClientPtr db,
                                                                        std::int64_t post_id, std::int64_t author_id,
                                                                        std::string source_key);

/**
 * @brief Looks up one video that the viewer is allowed to see.
 *
 * In this query and in find_videos_of_site(), `viewer` is the currently signed-in user (`std::nullopt` for
 * an anonymous visitor). A video follows its post: videos of public posts can be seen by anyone, videos of
 * private posts only by the author.
 *
 * @param db       Database client.
 * @param video_id Id of the video.
 * @param viewer   Signed-in user, or `std::nullopt` for an anonymous visitor.
 * @return The video, or `std::nullopt` when it does not exist or the viewer may not see it.
 * @throws drogon::orm::DrogonDbException when the query fails.
 */
drogon::Task<std::optional<post_video>> find_video(drogon::orm::DbClientPtr db, std::int64_t video_id,
                                                   std::optional<std::int64_t> viewer);

/**
 * @brief Returns the videos of all posts of a dive site that the viewer is allowed to see.
 *
 * The frontend fetches them in one request when it opens the card of a dive site and then distributes them
 * to the individual posts by `post_id`. The visibility rule is the one described at find_video().
 *
 * @param db      Database client.
 * @param site_id Id of the dive site.
 * @param viewer  Signed-in user, or `std::nullopt` for an anonymous visitor.
 * @return The visible videos, ordered by post, then by sort order, then by id; empty when there are none.
 * @throws drogon::orm::DrogonDbException when the query fails.
 */
drogon::Task<std::vector<post_video>> find_videos_of_site(drogon::orm::DbClientPtr db, std::int64_t site_id,
                                                          std::optional<std::int64_t> viewer);

/**
 * @brief Deletes a video from one of the user's own posts.
 *
 * @param db        Database client.
 * @param video_id  Id of the video.
 * @param author_id User making the request; must be the author of the post the video belongs to.
 * @return `true` when a row was deleted; `false` when the video does not exist or is not the user's own.
 * @throws drogon::orm::DrogonDbException when the query fails.
 */
drogon::Task<bool> delete_video(drogon::orm::DbClientPtr db, std::int64_t video_id, std::int64_t author_id);

/// @}

/// @name Background worker (synchronous; these block the calling thread)
/// @{

/** @brief One processing job that has been claimed. */
struct video_job {
    std::int64_t id{};       ///< Id of the video.
    std::string source_key;  ///< Object key of the uploaded source file.
    int attempts{};          ///< Number of processing attempts, including this one.
};

/**
 * @brief Claims one video that is waiting to be processed and marks it as "processing".
 *
 * A video that has been "processing" for longer than `stale_after` without a result (most likely the service
 * was restarted in the middle of processing it) is claimed again. If such a video has already used up all
 * of its attempts, it is marked as failed instead.
 *
 * @param db          Database client.
 * @param stale_after How long a video may stay in "processing" before it is considered abandoned.
 * @return The claimed job, or `std::nullopt` when there is nothing to claim.
 * @throws drogon::orm::DrogonDbException when a query fails.
 */
std::optional<video_job> claim_video_job(const drogon::orm::DbClientPtr& db, std::chrono::seconds stale_after);

/**
 * @brief Records a successful processing run: duration, size and the locations of the three derived files.
 *
 * The update only applies while the video is still in the "processing" state.
 *
 * @param db       Database client.
 * @param video_id Id of the video.
 * @param info     Duration and display size read from the source file.
 * @param keys     Object keys of the poster, preview and playback files.
 * @throws drogon::orm::DrogonDbException when the query fails.
 */
void mark_video_ready(const drogon::orm::DbClientPtr& db, std::int64_t video_id, const video_info& info,
                      const derived_keys& keys);

/**
 * @brief Records a failed processing run.
 *
 * The update only applies while the video is still in the "processing" state.
 *
 * @param db        Database client.
 * @param video_id  Id of the video.
 * @param error     Reason of the failure, stored in the `error` column.
 * @param permanent `true` when retrying is pointless (for example, the file is not a video at all), which
 *                  marks the video as failed. Otherwise the video is put back in the queue, unless it has
 *                  used up all of its attempts.
 * @throws drogon::orm::DrogonDbException when the query fails.
 */
void mark_video_failed(const drogon::orm::DbClientPtr& db, std::int64_t video_id, const std::string& error,
                       bool permanent);

/**
 * @brief Puts the videos that were being processed during the previous run back in the queue.
 *
 * Called when the service starts. The interrupted attempt does not count towards the number of attempts.
 *
 * @param db Database client.
 * @throws drogon::orm::DrogonDbException when the query fails.
 * @warning This assumes that only one backend process handles videos at any time. If several are to run in
 *          the future, remove this step and rely solely on the stale-job reclaiming in claim_video_job().
 */
void requeue_interrupted_videos(const drogon::orm::DbClientPtr& db);

/// @}

}  // namespace divingmap

#endif  // DIVINGMAP_VIDEOS_VIDEO_REPOSITORY_H
