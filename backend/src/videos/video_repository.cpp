/**
 * @file video_repository.cpp
 * @brief SQL queries behind the video repository functions.
 */
#include "videos/video_repository.h"

#include <utility>

namespace divingmap {

namespace {

/**
 * @brief Viewer id used for anonymous visitors.
 *
 * User ids are auto-incremented starting from 1, so 0 never matches any author.
 */
constexpr std::int64_t anonymous_id = 0;

/**
 * @brief Start of a query that selects the columns needed to read one video.
 *
 * The `videos` table is joined with `posts` so that callers can append conditions on the post.
 */
constexpr const char* select_sql = R"sql(
    select v.id, v.post_id, v.status, v.duration_ms, v.width, v.height,
           v.poster_key, v.preview_key, v.playback_key, v.error
      from videos v
      join posts p on p.id = v.post_id
)sql";

/**
 * @brief Statement that registers a video.
 *
 * A single statement does three things: it confirms that the post belongs to the user, checks the limit on
 * the number of videos, and inserts the row. The final select always returns one row: `found` tells whether
 * the post was found, `existing` is the number of videos the post already has, and a null `id` means that
 * nothing was inserted.
 *
 * Parameters: `$1` post id, `$2` author id, `$3` source key, `$4` maximum number of videos per post.
 */
constexpr const char* attach_sql = R"sql(
    with target as (
        select p.id, (select count(*) from videos v where v.post_id = p.id) as existing
          from posts p
         where p.id = $1::bigint and p.user_id = $2::bigint
    ), inserted as (
        insert into videos (post_id, source_key, sort_order)
        select id, $3, existing::int from target where existing < $4::bigint
        on conflict (source_key) do nothing
        returning id
    )
    select exists(select 1 from target) as found,
           coalesce((select existing from target), 0) as existing,
           (select id from inserted) as id
)sql";

/**
 * @brief Reads a nullable column.
 *
 * @tparam T   Type to convert the column value to.
 * @param row  Result row.
 * @param name Column name.
 * @return The value, or `std::nullopt` when the column is null.
 */
template <typename T>
std::optional<T> optional_column(const drogon::orm::Row& row, const char* name) {
    return row[name].isNull() ? std::nullopt : std::optional<T>{row[name].as<T>()};
}

/**
 * @brief Builds a post_video from a row selected with select_sql.
 *
 * @param row Result row.
 * @return The video. A status text that is not recognized is mapped to video_status::failed.
 */
post_video video_from_row(const drogon::orm::Row& row) {
    return post_video{
        .id = row["id"].as<std::int64_t>(),
        .post_id = row["post_id"].as<std::int64_t>(),
        // The database has a check constraint, so no other value can occur; should one occur anyway,
        // showing the video as failed is the safest choice.
        .status = video_status_from_string(row["status"].as<std::string>()).value_or(video_status::failed),
        .duration_ms = optional_column<int>(row, "duration_ms"),
        .width = optional_column<int>(row, "width"),
        .height = optional_column<int>(row, "height"),
        .poster_key = optional_column<std::string>(row, "poster_key"),
        .preview_key = optional_column<std::string>(row, "preview_key"),
        .playback_key = optional_column<std::string>(row, "playback_key"),
        .error = optional_column<std::string>(row, "error"),
    };
}

}  // namespace

/**
 * @brief Registers an uploaded file as a pending video of a post, using attach_sql.
 *
 * @param db         Database client.
 * @param post_id    Post the video is attached to.
 * @param author_id  User making the request; must be the author of the post.
 * @param source_key Object key of the uploaded file.
 * @return The new video (`id` and `post_id` filled in) on success. Otherwise `post_not_found` when the post
 *         does not exist or belongs to someone else, `too_many_videos` when the post has reached
 *         max_videos_per_post, and `already_attached` when the source key is already registered.
 * @throws drogon::orm::DrogonDbException when the query fails.
 */
drogon::Task<tl::expected<post_video, attach_video_error>> attach_video(drogon::orm::DbClientPtr db,
                                                                        std::int64_t post_id, std::int64_t author_id,
                                                                        std::string source_key) {
    const auto rows = co_await db->execSqlCoro(attach_sql, post_id, author_id, source_key, max_videos_per_post);
    const auto& row = rows[0];

    if (!row["found"].as<bool>()) {
        co_return tl::unexpected(attach_video_error::post_not_found);
    }
    if (row["id"].isNull()) {
        co_return tl::unexpected(row["existing"].as<std::int64_t>() >= max_videos_per_post
                                     ? attach_video_error::too_many_videos
                                     : attach_video_error::already_attached);
    }
    co_return post_video{.id = row["id"].as<std::int64_t>(), .post_id = post_id};
}

/**
 * @brief Looks up one video whose post is public or belongs to the viewer.
 *
 * @param db       Database client.
 * @param video_id Id of the video.
 * @param viewer   Signed-in user, or `std::nullopt` for an anonymous visitor.
 * @return The video, or `std::nullopt` when it does not exist or the viewer may not see it.
 * @throws drogon::orm::DrogonDbException when the query fails.
 */
drogon::Task<std::optional<post_video>> find_video(drogon::orm::DbClientPtr db, std::int64_t video_id,
                                                   std::optional<std::int64_t> viewer) {
    static const std::string sql = std::string{select_sql} +
                                   " where v.id = $1::bigint"
                                   "   and (p.visibility = 'public' or p.user_id = $2::bigint)";

    const auto rows = co_await db->execSqlCoro(sql, video_id, viewer.value_or(anonymous_id));
    if (rows.empty()) {
        co_return std::nullopt;
    }
    co_return video_from_row(rows[0]);
}

/**
 * @brief Returns the videos of the posts of a dive site that are public or belong to the viewer.
 *
 * @param db      Database client.
 * @param site_id Id of the dive site.
 * @param viewer  Signed-in user, or `std::nullopt` for an anonymous visitor.
 * @return The visible videos, ordered by post id, sort order and video id; empty when there are none.
 * @throws drogon::orm::DrogonDbException when the query fails.
 */
drogon::Task<std::vector<post_video>> find_videos_of_site(drogon::orm::DbClientPtr db, std::int64_t site_id,
                                                          std::optional<std::int64_t> viewer) {
    static const std::string sql = std::string{select_sql} +
                                   " where p.site_id = $1::bigint"
                                   "   and (p.visibility = 'public' or p.user_id = $2::bigint)"
                                   " order by v.post_id, v.sort_order, v.id";

    const auto rows = co_await db->execSqlCoro(sql, site_id, viewer.value_or(anonymous_id));

    std::vector<post_video> videos;
    videos.reserve(rows.size());
    for (const auto& row : rows) {
        videos.push_back(video_from_row(row));
    }
    co_return videos;
}

/**
 * @brief Deletes a video if the post it belongs to was written by the given user.
 *
 * @param db        Database client.
 * @param video_id  Id of the video.
 * @param author_id User making the request.
 * @return `true` when a row was deleted; `false` when the video does not exist or is not the user's own.
 * @throws drogon::orm::DrogonDbException when the query fails.
 */
drogon::Task<bool> delete_video(drogon::orm::DbClientPtr db, std::int64_t video_id, std::int64_t author_id) {
    const auto rows = co_await db->execSqlCoro(
        "delete from videos v using posts p"
        " where v.id = $1::bigint and p.id = v.post_id and p.user_id = $2::bigint"
        " returning v.id",
        video_id, author_id);
    co_return !rows.empty();
}

/**
 * @brief Claims the oldest video that is pending, or stuck in "processing", and marks it as "processing".
 *
 * Stuck videos that have used up max_video_attempts are marked as failed first. Claiming increments the
 * attempt counter.
 *
 * @param db          Database client.
 * @param stale_after How long a video may stay in "processing" before it counts as stuck.
 * @return The claimed job, or `std::nullopt` when there is nothing to claim.
 * @throws drogon::orm::DrogonDbException when a query fails.
 */
std::optional<video_job> claim_video_job(const drogon::orm::DbClientPtr& db, std::chrono::seconds stale_after) {
    const auto stale_seconds = static_cast<std::int64_t>(stale_after.count());

    // First deal with the videos that are stuck in "processing" and have already used up their attempts:
    // they must not be claimed again.
    db->execSqlSync(
        "update videos set status = 'failed', error = '处理多次中断，已放弃', updated_at = now()"
        " where status = 'processing'"
        "   and updated_at < now() - make_interval(secs => $1::bigint)"
        "   and attempts >= $2::int",
        stale_seconds, max_video_attempts);

    // for update skip locked: if several processing processes run at the same time in the future, they
    // will not claim the same row and will not wait for each other either.
    const auto rows = db->execSqlSync(
        "update videos set status = 'processing', attempts = attempts + 1, updated_at = now()"
        " where id = (select id from videos"
        "              where status = 'pending'"
        "                 or (status = 'processing' and updated_at < now() - make_interval(secs => $1::bigint))"
        "              order by id"
        "              limit 1"
        "                for update skip locked)"
        " returning id, source_key, attempts",
        stale_seconds);
    if (rows.empty()) {
        return std::nullopt;
    }
    return video_job{
        .id = rows[0]["id"].as<std::int64_t>(),
        .source_key = rows[0]["source_key"].as<std::string>(),
        .attempts = rows[0]["attempts"].as<int>(),
    };
}

/**
 * @brief Marks a video as ready and stores its duration, size and derived keys; clears the stored error.
 *
 * @param db       Database client.
 * @param video_id Id of the video.
 * @param info     Duration and display size read from the source file.
 * @param keys     Object keys of the poster, preview and playback files.
 * @throws drogon::orm::DrogonDbException when the query fails.
 */
void mark_video_ready(const drogon::orm::DbClientPtr& db, std::int64_t video_id, const video_info& info,
                      const derived_keys& keys) {
    // The condition status = 'processing' is there so that this result is discarded when the video was
    // deleted, or claimed again by someone else, while it was being processed.
    db->execSqlSync(
        "update videos set status = 'ready', duration_ms = $2::int, width = $3::int, height = $4::int,"
        "       poster_key = $5, preview_key = $6, playback_key = $7, error = null, updated_at = now()"
        " where id = $1::bigint and status = 'processing'",
        video_id, static_cast<int>(info.duration.count()), info.width, info.height, keys.poster, keys.preview,
        keys.playback);
}

/**
 * @brief Stores the failure reason and sets the status to "failed" or back to "pending".
 *
 * @param db        Database client.
 * @param video_id  Id of the video.
 * @param error     Reason of the failure.
 * @param permanent `true` marks the video as failed regardless of the attempt count; otherwise it becomes
 *                  failed only when max_video_attempts has been reached, and pending again if not.
 * @throws drogon::orm::DrogonDbException when the query fails.
 */
void mark_video_failed(const drogon::orm::DbClientPtr& db, std::int64_t video_id, const std::string& error,
                       bool permanent) {
    db->execSqlSync(
        "update videos"
        "   set status = case when $3::boolean or attempts >= $4::int then 'failed' else 'pending' end,"
        "       error = $2, updated_at = now()"
        " where id = $1::bigint and status = 'processing'",
        // The boolean is written as text and converted by SQL, so that nothing depends on the database
        // driver's support for bool parameters.
        video_id, error, permanent ? "true" : "false", max_video_attempts);
}

/**
 * @brief Sets every "processing" video back to "pending" and takes back the interrupted attempt.
 *
 * @param db Database client.
 * @throws drogon::orm::DrogonDbException when the query fails.
 */
void requeue_interrupted_videos(const drogon::orm::DbClientPtr& db) {
    db->execSqlSync(
        "update videos set status = 'pending', attempts = greatest(attempts - 1, 0), updated_at = now()"
        " where status = 'processing'");
}

}  // namespace divingmap
