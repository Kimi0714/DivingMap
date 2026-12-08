/**
 * @file post_repository.h
 * @brief Database access for trip posts.
 *
 * All functions are coroutines and take their parameters by value, so that nothing dangles while a
 * coroutine is suspended.
 */
#ifndef DIVINGMAP_POSTS_POST_REPOSITORY_H
#define DIVINGMAP_POSTS_POST_REPOSITORY_H

#include <cstdint>
#include <optional>
#include <vector>

#include <drogon/orm/DbClient.h>
#include <drogon/utils/coroutine.h>

#include "posts/post.h"

namespace divingmap {

/**
 * @brief Inserts a trip post and its photos, and also marks the dive site as visited.
 *
 * The three writes are done atomically in a single SQL statement.
 *
 * @param db Database client.
 * @param post Validated post data.
 * @param author_id Id of the author.
 * @return The id of the new post on success. `std::nullopt` when the dive site does not exist.
 * @throws drogon::orm::DrogonDbException When the statement fails.
 */
drogon::Task<std::optional<std::int64_t>> insert_post(drogon::orm::DbClientPtr db, new_post post,
                                                      std::int64_t author_id);

/**
 * @brief Finds the trip posts of a dive site, newest first.
 *
 * In this query and in @ref find_post, `viewer` is the logged-in user (`std::nullopt` for anonymous
 * access): public posts are visible to everyone, private posts only to their author.
 *
 * @param db Database client.
 * @param site_id Id of the dive site.
 * @param viewer Id of the logged-in user, or `std::nullopt`.
 * @param limit Maximum number of posts to return.
 * @return The posts visible to the viewer, at most `limit` of them; empty when the site does not exist.
 * @throws drogon::orm::DrogonDbException When the query fails.
 */
drogon::Task<std::vector<trip_post>> find_posts_of_site(drogon::orm::DbClientPtr db, std::int64_t site_id,
                                                   std::optional<std::int64_t> viewer, std::size_t limit);

/**
 * @brief Finds one trip post by id.
 * @param db Database client.
 * @param post_id Id of the post.
 * @param viewer Id of the logged-in user, or `std::nullopt`; decides whether a private post is visible.
 * @return The post, or `std::nullopt` when it does not exist or is not visible to the viewer.
 * @throws drogon::orm::DrogonDbException When the query fails.
 */
drogon::Task<std::optional<trip_post>> find_post(drogon::orm::DbClientPtr db, std::int64_t post_id,
                                            std::optional<std::int64_t> viewer);

/**
 * @brief Deletes a trip post of the given author.
 * @param db Database client.
 * @param post_id Id of the post.
 * @param author_id Id of the user who requests the deletion.
 * @return `true` when the post was deleted. `false` when the post does not exist or belongs to
 *         somebody else.
 * @throws drogon::orm::DrogonDbException When the statement fails.
 */
drogon::Task<bool> delete_post(drogon::orm::DbClientPtr db, std::int64_t post_id, std::int64_t author_id);

}  // namespace divingmap

#endif  // DIVINGMAP_POSTS_POST_REPOSITORY_H
