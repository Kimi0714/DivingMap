/**
 * @file post_repository.cpp
 * @brief SQL statements and row mapping for trip posts.
 */
#include "posts/post_repository.h"

#include <memory>
#include <sstream>
#include <string>

#include <fmt/format.h>

namespace divingmap {

namespace {

/**
 * @brief Inserts a trip post, its photos and the "visited" mark of the author.
 *
 * Data-modifying CTEs combine the three writes into one statement, so they either all succeed or all
 * fail and no explicit transaction is needed. The photo list is passed as a single JSON string parameter
 * and expanded into rows in the SQL. The optional date and depth use an empty string for "not given",
 * which `nullif` turns into NULL.
 *
 * Parameters: $1 is the site id, $2 the author id, $3 the title, $4 the content, $5 the dive date, $6
 * the maximum depth, $7 the visibility, and $8 the photos as JSON. The result has no row when the dive
 * site does not exist.
 */
constexpr const char* insert_sql = R"sql(
    with new_post as (
        insert into posts (site_id, user_id, title, content, dive_date, max_depth_m, visibility)
        select s.id, $2::bigint, $3, $4, nullif($5, '')::date, nullif($6, '')::numeric, $7
          from dive_sites s
         where s.id = $1::bigint
        returning id
    ), new_photos as (
        insert into photos (post_id, object_key, width, height, sort_order)
        select new_post.id, item->>'key', (item->>'width')::int, (item->>'height')::int, ord::int
          from new_post
         cross join jsonb_array_elements($8::jsonb) with ordinality as e (item, ord)
    ), new_visit as (
        insert into visits (user_id, site_id, visited_at)
        select $2::bigint, $1::bigint, nullif($5, '')::date
          from new_post
        on conflict do nothing
    )
    select id from new_post
)sql";

/**
 * @brief The `select` part shared by the two queries.
 *
 * The photos are aggregated into one JSON array by a subquery, which avoids a one-to-many join followed
 * by de-duplication.
 */
constexpr const char* select_sql = R"sql(
    select p.id,
           p.site_id,
           p.user_id as author_id,
           u.nickname as author_nickname,
           p.title,
           p.content,
           p.dive_date::text as dive_date,
           p.max_depth_m::float8 as max_depth_m,
           p.visibility,
           to_char(p.created_at at time zone 'UTC', 'YYYY-MM-DD"T"HH24:MI:SS"Z"') as created_at,
           coalesce((select json_agg(json_build_object('key', ph.object_key,
                                                       'width', ph.width,
                                                       'height', ph.height)
                                     order by ph.sort_order, ph.id)
                       from photos ph
                      where ph.post_id = p.id),
                    '[]'::json)::text as photos
      from posts p
      join users u on u.id = p.user_id
)sql";

/**
 * @brief User id passed to the queries for anonymous access.
 *
 * User ids auto-increment starting from 1, so 0 never matches any author.
 */
constexpr std::int64_t anonymous_id = 0;

/**
 * @brief Serializes a JSON value without indentation or line breaks.
 * @param value Value to serialize.
 * @return The compact JSON text.
 */
std::string to_compact_json(const Json::Value& value) {
    Json::StreamWriterBuilder builder;
    builder["indentation"] = "";
    return Json::writeString(builder, value);
}

/**
 * @brief Parses JSON text.
 * @param text Text to parse.
 * @return The parsed value, or an empty JSON array when the text is not valid JSON.
 */
Json::Value parse_json(const std::string& text) {
    Json::Value value;
    Json::CharReaderBuilder builder;
    std::istringstream stream{text};
    std::string errors;
    if (!Json::parseFromStream(builder, stream, &value, &errors)) {
        return Json::Value{Json::arrayValue};
    }
    return value;
}

/**
 * @brief Builds a trip post from a row selected with @ref select_sql.
 * @param row Result row.
 * @return The trip post; `dive_date` and `max_depth_m` are empty when the columns are NULL.
 */
trip_post post_from_row(const drogon::orm::Row& row) {
    return trip_post{
        .id = row["id"].as<std::int64_t>(),
        .site_id = row["site_id"].as<std::int64_t>(),
        .author_id = row["author_id"].as<std::int64_t>(),
        .author_nickname = row["author_nickname"].as<std::string>(),
        .title = row["title"].as<std::string>(),
        .content = row["content"].as<std::string>(),
        .dive_date = row["dive_date"].isNull() ? std::nullopt : std::optional{row["dive_date"].as<std::string>()},
        .max_depth_m = row["max_depth_m"].isNull() ? std::nullopt : std::optional{row["max_depth_m"].as<double>()},
        .visibility = row["visibility"].as<std::string>(),
        .created_at = row["created_at"].as<std::string>(),
        .photos = photos_from_json(parse_json(row["photos"].as<std::string>())),
    };
}

}  // namespace

/**
 * @brief Inserts a trip post and its photos, and marks the dive site as visited by the author.
 * @param db Database client.
 * @param post Validated post data.
 * @param author_id Id of the author.
 * @return The id of the new post on success. `std::nullopt` when the dive site does not exist.
 * @throws drogon::orm::DrogonDbException When the statement fails.
 */
drogon::Task<std::optional<std::int64_t>> insert_post(drogon::orm::DbClientPtr db, new_post post,
                                                      std::int64_t author_id) {
    const std::string depth = post.max_depth_m ? fmt::format("{:.1f}", *post.max_depth_m) : std::string{};

    const auto rows = co_await db->execSqlCoro(insert_sql, post.site_id, author_id, post.title, post.content,
                                               post.dive_date.value_or(""), depth, post.visibility,
                                               to_compact_json(photos_to_json(post.photos)));
    if (rows.empty()) {
        co_return std::nullopt;
    }
    co_return rows[0]["id"].as<std::int64_t>();
}

/**
 * @brief Finds the trip posts of a dive site that are visible to the viewer, newest first.
 * @param db Database client.
 * @param site_id Id of the dive site.
 * @param viewer Id of the logged-in user, or `std::nullopt` for anonymous access.
 * @param limit Maximum number of posts to return.
 * @return The posts, at most `limit` of them.
 * @throws drogon::orm::DrogonDbException When the query fails.
 */
drogon::Task<std::vector<trip_post>> find_posts_of_site(drogon::orm::DbClientPtr db, std::int64_t site_id,
                                                   std::optional<std::int64_t> viewer, std::size_t limit) {
    static const std::string sql = std::string{select_sql} +
                                   " where p.site_id = $1::bigint"
                                   "   and (p.visibility = 'public' or p.user_id = $2::bigint)"
                                   " order by p.created_at desc, p.id desc"
                                   " limit $3::bigint";

    const auto rows =
        co_await db->execSqlCoro(sql, site_id, viewer.value_or(anonymous_id), static_cast<std::int64_t>(limit));

    std::vector<trip_post> posts;
    posts.reserve(rows.size());
    for (const auto& row : rows) {
        posts.push_back(post_from_row(row));
    }
    co_return posts;
}

/**
 * @brief Finds one trip post by id.
 * @param db Database client.
 * @param post_id Id of the post.
 * @param viewer Id of the logged-in user, or `std::nullopt` for anonymous access.
 * @return The post, or `std::nullopt` when it does not exist or is not visible to the viewer.
 * @throws drogon::orm::DrogonDbException When the query fails.
 */
drogon::Task<std::optional<trip_post>> find_post(drogon::orm::DbClientPtr db, std::int64_t post_id,
                                            std::optional<std::int64_t> viewer) {
    static const std::string sql = std::string{select_sql} +
                                   " where p.id = $1::bigint"
                                   "   and (p.visibility = 'public' or p.user_id = $2::bigint)";

    const auto rows = co_await db->execSqlCoro(sql, post_id, viewer.value_or(anonymous_id));
    if (rows.empty()) {
        co_return std::nullopt;
    }
    co_return post_from_row(rows[0]);
}

/**
 * @brief Deletes a trip post of the given author.
 * @param db Database client.
 * @param post_id Id of the post.
 * @param author_id Id of the user who requests the deletion.
 * @return `true` when the post was deleted. `false` when the post does not exist or belongs to
 *         somebody else.
 * @throws drogon::orm::DrogonDbException When the statement fails.
 */
drogon::Task<bool> delete_post(drogon::orm::DbClientPtr db, std::int64_t post_id, std::int64_t author_id) {
    const auto rows = co_await db->execSqlCoro(
        "delete from posts where id = $1::bigint and user_id = $2::bigint returning id", post_id, author_id);
    co_return !rows.empty();
}

}  // namespace divingmap
