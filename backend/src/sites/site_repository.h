/**
 * @file site_repository.h
 * @brief Database access for dive sites and "visited" marks.
 *
 * All functions are coroutines and take their parameters by value: after a coroutine suspends, the stack
 * frame of the caller may already be gone, and a reference would dangle.
 */
#ifndef DIVINGMAP_SITES_SITE_REPOSITORY_H
#define DIVINGMAP_SITES_SITE_REPOSITORY_H

#include <cstddef>
#include <cstdint>
#include <optional>
#include <vector>

#include <drogon/orm/DbClient.h>
#include <drogon/utils/coroutine.h>

#include "geo/bbox.h"
#include "sites/site.h"

namespace divingmap {

/**
 * @brief Filters dive sites by whether they have been visited.
 *
 * An enum class is used instead of a bool so that the call site reads `site_filter::visited_only` and
 * nobody has to look up the function signature to guess what a bare `true` means.
 */
enum class site_filter {
    all,           ///< All dive sites.
    visited_only,  ///< Only the sites the current user has visited; the result is empty for anonymous access.
};

/**
 * @brief Finds the dive sites inside a rectangle, ordered by id.
 *
 * Coroutine parameters are all passed by value: after the coroutine suspends, the stack frame of the
 * caller may already have been destroyed, and a reference would dangle.
 *
 * @param db Database client.
 * @param bbox Query rectangle; it may cross the 180° meridian.
 * @param viewer Id of the logged-in user, used to fill in `visited` and `deletable` of every site;
 *        `std::nullopt` for anonymous access.
 * @param limit Maximum number of sites to return.
 * @param filter Whether to return all sites or only those the viewer has visited.
 * @return The sites found, at most `limit` of them.
 * @throws drogon::orm::DrogonDbException When the query fails.
 */
drogon::Task<std::vector<dive_site>> find_sites_in_bbox(drogon::orm::DbClientPtr db, bounding_box bbox,
                                                   std::optional<std::int64_t> viewer, std::size_t limit,
                                                   site_filter filter = site_filter::all);

/**
 * @brief Picks random dive sites that the viewer has not visited and that have at least one public post.
 * @param db Database client.
 * @param viewer Id of the logged-in user; `std::nullopt` for anonymous access, in which case every site
 *        counts as not visited.
 * @param limit Maximum number of sites to return.
 * @param avoid Ids of sites to avoid if possible. They are only used to fill up the result when there
 *        are fewer than `limit` other sites.
 * @return At most `limit` sites in random order, with the sites listed in `avoid` last. `visited` is
 *         always `false`.
 * @throws drogon::orm::DrogonDbException When the query fails.
 */
drogon::Task<std::vector<dive_site>> find_random_unvisited_sites(drogon::orm::DbClientPtr db,
                                                            std::optional<std::int64_t> viewer, std::size_t limit,
                                                            std::vector<std::int64_t> avoid);

/**
 * @brief Inserts a dive site.
 * @param db Database client.
 * @param site Validated site data.
 * @param created_by Id of the user who creates the site.
 * @return The complete record including the new id, with `post_count` 0, `visited` false and
 *         `deletable` true.
 * @throws drogon::orm::DrogonDbException When the insert fails.
 */
drogon::Task<dive_site> insert_site(drogon::orm::DbClientPtr db, new_site site, std::int64_t created_by);

/**
 * @brief Outcome of @ref delete_site.
 */
enum class delete_site_result {
    deleted,         ///< The site was deleted.
    not_found,       ///< The site does not exist.
    not_creator,     ///< The site was not created by this user.
    used_by_others,  ///< Somebody else has visited the site or written a trip post about it.
};

/**
 * @brief Deletes a dive site.
 *
 * Only the creator may delete a site, and only when nobody else has visited it or written a trip post
 * about it. The creator's own trip posts and "visited" mark for this site are deleted along with it.
 *
 * @param db Database client.
 * @param site_id Id of the site to delete.
 * @param user_id Id of the user who requests the deletion.
 * @return @ref delete_site_result::deleted when the site was removed, otherwise the reason why it was not.
 * @throws drogon::orm::DrogonDbException When the statement fails.
 */
drogon::Task<delete_site_result> delete_site(drogon::orm::DbClientPtr db, std::int64_t site_id,
                                             std::int64_t user_id);

/**
 * @brief Sets or clears the "visited" mark of a user on a dive site.
 *
 * Marking a site twice and clearing a mark twice both count as success.
 *
 * @param db Database client.
 * @param user_id Id of the user.
 * @param site_id Id of the site.
 * @param visited `true` to set the mark, `false` to clear it.
 * @return `true` when the site exists, `false` when it does not.
 * @throws drogon::orm::DrogonDbException When the statement fails.
 */
drogon::Task<bool> set_visited(drogon::orm::DbClientPtr db, std::int64_t user_id, std::int64_t site_id, bool visited);

}  // namespace divingmap

#endif  // DIVINGMAP_SITES_SITE_REPOSITORY_H
