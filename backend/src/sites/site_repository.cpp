/**
 * @file site_repository.cpp
 * @brief SQL statements and row mapping for dive sites and "visited" marks.
 */
#include "sites/site_repository.h"

#include <cstdint>
#include <string>

#include <fmt/format.h>
#include <fmt/ranges.h>

namespace divingmap {

namespace {

/**
 * @brief Selects the dive sites inside one of two rectangles.
 *
 * `location` has the type geography. To filter by rectangle it is cast to geometry and tested with `&&`
 * for bounding box intersection, which lets the expression index `dive_sites_location_geom_idx` be used.
 * There are two rectangles in order to support a view that crosses the 180° meridian; see
 * @ref split_at_antimeridian.
 *
 * Parameters: $1 to $4 are west, south, east and north of the first rectangle, $5 to $8 those of the
 * second, $9 is the row limit, $10 the id of the viewer, and $11 selects only the sites the viewer has
 * visited when it is true.
 */
constexpr const char* find_in_bbox_sql = R"sql(
    select s.id,
           s.name,
           s.country,
           ST_X(s.location::geometry) as lon,
           ST_Y(s.location::geometry) as lat,
           (select count(*) from posts p
             where p.site_id = s.id and p.visibility = 'public') as post_count,
           exists (select 1 from visits v
                    where v.site_id = s.id and v.user_id = $10::bigint) as visited,
           coalesce(s.created_by = $10::bigint
                    and not exists (select 1 from visits v
                                     where v.site_id = s.id and v.user_id <> $10::bigint)
                    and not exists (select 1 from posts p
                                     where p.site_id = s.id and p.user_id <> $10::bigint),
                    false) as deletable
      from dive_sites s
     where (s.location::geometry && ST_MakeEnvelope($1::float8, $2::float8, $3::float8, $4::float8, 4326)
            or s.location::geometry && ST_MakeEnvelope($5::float8, $6::float8, $7::float8, $8::float8, 4326))
       -- When $11 is true, keep only the sites the current user has visited.
       and (not $11::bool
            or exists (select 1 from visits v
                        where v.site_id = s.id and v.user_id = $10::bigint))
     order by s.id
     limit $9::bigint
)sql";

/**
 * @brief "Discover": picks a few random dive sites that the current user has not visited and that have
 *        public trip posts.
 *
 * `order by random()` has to generate a random number for every row and then sort, which is slow when
 * the table is large. That is not a problem at the data volume of a learning project; if it ever needs
 * optimizing, it can be replaced with `tablesample` or with picking random ids.
 *
 * Parameters: $1 is the id of the viewer, $2 the row limit, and $3 the text form of an array of site ids
 * to avoid, which are sorted last instead of being filtered out.
 */
constexpr const char* find_random_unvisited_sql = R"sql(
    select s.id,
           s.name,
           s.country,
           ST_X(s.location::geometry) as lon,
           ST_Y(s.location::geometry) as lat,
           (select count(*) from posts p
             where p.site_id = s.id and p.visibility = 'public') as post_count,
           false as visited,
           coalesce(s.created_by = $1::bigint
                    and not exists (select 1 from visits v
                                     where v.site_id = s.id and v.user_id <> $1::bigint)
                    and not exists (select 1 from posts p
                                     where p.site_id = s.id and p.user_id <> $1::bigint),
                    false) as deletable
      from dive_sites s
     where exists (select 1 from posts p
                    where p.site_id = s.id and p.visibility = 'public')
       and not exists (select 1 from visits v
                        where v.site_id = s.id and v.user_id = $1::bigint)
     -- $3 holds the sites to avoid this time. They sort last instead of being filtered out:
     -- when there are not enough unseen sites they still fill the result. false sorts before true.
     order by s.id = any($3::bigint[]), random()
     limit $2::bigint
)sql";

/**
 * @brief Inserts a dive site and returns its id.
 *
 * Parameters: $1 is the name, $2 the longitude, $3 the latitude, $4 the country (an empty string is
 * stored as NULL), and $5 the id of the creator.
 */
constexpr const char* insert_sql = R"sql(
    insert into dive_sites (name, location, country, created_by)
    values ($1,
            ST_SetSRID(ST_MakePoint($2::float8, $3::float8), 4326)::geography,
            nullif($4, ''),
            $5::bigint)
    returning id
)sql";

/**
 * @brief Marks a dive site as visited and reports whether the site exists.
 *
 * This statement and @ref unmark_visited_sql both use a CTE to combine "modify visits" and "does the
 * site exist" into a single round trip. Parameters: $1 is the user id, $2 the site id.
 */
constexpr const char* mark_visited_sql = R"sql(
    with site as (select id from dive_sites where id = $2::bigint),
         inserted as (insert into visits (user_id, site_id)
                      select $1::bigint, id from site
                      on conflict do nothing)
    select exists (select 1 from site) as found
)sql";

/**
 * @brief Removes the "visited" mark from a dive site and reports whether the site exists.
 *
 * Parameters: $1 is the user id, $2 the site id.
 */
constexpr const char* unmark_visited_sql = R"sql(
    with deleted as (delete from visits where user_id = $1::bigint and site_id = $2::bigint)
    select exists (select 1 from dive_sites where id = $2::bigint) as found
)sql";

/**
 * @brief Checks whether a dive site may be deleted and deletes it, in one statement.
 *
 * Doing "check + delete" in a single statement means no other request can get in between the two steps.
 * `target` finds out whether the site was created by this user and whether somebody else has visited it
 * or written a trip post about it; `deleted` only really deletes it when both conditions are met. The
 * trip posts and "visited" marks of the site itself are removed by foreign key cascades.
 *
 * Parameters: $1 is the site id, $2 the user id. The result has no row when the site does not exist.
 */
constexpr const char* delete_sql = R"sql(
    with target as (
        select s.id,
               coalesce(s.created_by = $2::bigint, false) as mine,
               exists (select 1 from visits v where v.site_id = s.id and v.user_id <> $2::bigint)
               or exists (select 1 from posts p where p.site_id = s.id and p.user_id <> $2::bigint) as used_by_others
          from dive_sites s
         where s.id = $1::bigint
    ), deleted as (
        delete from dive_sites
         where id in (select id from target where mine and not used_by_others)
    )
    select mine, used_by_others from target
)sql";

/**
 * @brief User id passed to the queries for anonymous access.
 *
 * User ids auto-increment starting from 1, so 0 never matches any row in `visits`.
 */
constexpr std::int64_t anonymous_id = 0;

/**
 * @brief Builds a dive site from a result row.
 * @param row Row with the columns `id`, `name`, `lon`, `lat`, `country`, `post_count`, `visited` and
 *        `deletable`.
 * @return The dive site; `country` is empty when the column is NULL.
 */
dive_site site_from_row(const drogon::orm::Row& row) {
    return dive_site{
        .id = row["id"].as<std::int64_t>(),
        .name = row["name"].as<std::string>(),
        .lon = row["lon"].as<double>(),
        .lat = row["lat"].as<double>(),
        .country = row["country"].isNull() ? std::nullopt : std::optional{row["country"].as<std::string>()},
        .post_count = row["post_count"].as<std::int64_t>(),
        .visited = row["visited"].as<bool>(),
        .deletable = row["deletable"].as<bool>(),
    };
}

/**
 * @brief Builds dive sites from all rows of a result.
 * @param rows Query result; see @ref site_from_row for the required columns.
 * @return One dive site per row, in result order.
 */
std::vector<dive_site> sites_from_rows(const drogon::orm::Result& rows) {
    std::vector<dive_site> sites;
    sites.reserve(rows.size());
    for (const auto& row : rows) {
        sites.push_back(site_from_row(row));
    }
    return sites;
}

}  // namespace

/**
 * @brief Finds the dive sites inside a rectangle, ordered by id.
 * @param db Database client.
 * @param bbox Query rectangle; split at the 180° meridian when it crosses it.
 * @param viewer Id of the logged-in user; `std::nullopt` for anonymous access.
 * @param limit Maximum number of sites to return.
 * @param filter Whether to return all sites or only those the viewer has visited.
 * @return The sites found, at most `limit` of them.
 * @throws drogon::orm::DrogonDbException When the query fails.
 */
drogon::Task<std::vector<dive_site>> find_sites_in_bbox(drogon::orm::DbClientPtr db, bounding_box bbox,
                                                   std::optional<std::int64_t> viewer, std::size_t limit,
                                                   site_filter filter) {
    const auto [first, second] = split_at_antimeridian(bbox);

    const auto rows = co_await db->execSqlCoro(
        find_in_bbox_sql,
        first.west, first.south, first.east, first.north,
        second.west, second.south, second.east, second.north,
        static_cast<std::int64_t>(limit),
        viewer.value_or(anonymous_id),
        filter == site_filter::visited_only);

    co_return sites_from_rows(rows);
}

/**
 * @brief Picks random dive sites that the viewer has not visited and that have at least one public post.
 * @param db Database client.
 * @param viewer Id of the logged-in user; `std::nullopt` for anonymous access.
 * @param limit Maximum number of sites to return.
 * @param avoid Ids of sites to avoid if possible; they are sorted last.
 * @return At most `limit` sites.
 * @throws drogon::orm::DrogonDbException When the query fails.
 */
drogon::Task<std::vector<dive_site>> find_random_unvisited_sites(drogon::orm::DbClientPtr db,
                                                            std::optional<std::int64_t> viewer, std::size_t limit,
                                                            std::vector<std::int64_t> avoid) {
    // The array is passed in PostgreSQL's text form "{1,2,3}" and cast to bigint[] in the SQL.
    const std::string avoid_array = fmt::format("{{{}}}", fmt::join(avoid, ","));
    const auto rows = co_await db->execSqlCoro(find_random_unvisited_sql, viewer.value_or(anonymous_id),
                                               static_cast<std::int64_t>(limit), avoid_array);
    co_return sites_from_rows(rows);
}

/**
 * @brief Inserts a dive site.
 * @param db Database client.
 * @param site Validated site data.
 * @param created_by Id of the user who creates the site.
 * @return The complete record including the new id.
 * @throws drogon::orm::DrogonDbException When the insert fails.
 */
drogon::Task<dive_site> insert_site(drogon::orm::DbClientPtr db, new_site site, std::int64_t created_by) {
    const auto rows =
        co_await db->execSqlCoro(insert_sql, site.name, site.lon, site.lat, site.country.value_or(""), created_by);

    co_return dive_site{
        .id = rows[0]["id"].as<std::int64_t>(),
        .name = std::move(site.name),
        .lon = site.lon,
        .lat = site.lat,
        .country = std::move(site.country),
        .post_count = 0,
        .visited = false,
        // Nobody has visited a site that was just created.
        .deletable = true,
    };
}

/**
 * @brief Sets or clears the "visited" mark of a user on a dive site.
 * @param db Database client.
 * @param user_id Id of the user.
 * @param site_id Id of the site.
 * @param visited `true` to set the mark, `false` to clear it.
 * @return `true` when the site exists, `false` when it does not.
 * @throws drogon::orm::DrogonDbException When the statement fails.
 */
drogon::Task<bool> set_visited(drogon::orm::DbClientPtr db, std::int64_t user_id, std::int64_t site_id, bool visited) {
    const auto rows = co_await db->execSqlCoro(visited ? mark_visited_sql : unmark_visited_sql, user_id, site_id);
    co_return rows[0]["found"].as<bool>();
}

/**
 * @brief Deletes a dive site if the user created it and nobody else has used it.
 * @param db Database client.
 * @param site_id Id of the site to delete.
 * @param user_id Id of the user who requests the deletion.
 * @return @ref delete_site_result::deleted when the site was removed, otherwise the reason why it was not.
 * @throws drogon::orm::DrogonDbException When the statement fails.
 */
drogon::Task<delete_site_result> delete_site(drogon::orm::DbClientPtr db, std::int64_t site_id,
                                             std::int64_t user_id) {
    const auto rows = co_await db->execSqlCoro(delete_sql, site_id, user_id);
    if (rows.empty()) {
        co_return delete_site_result::not_found;
    }
    if (!rows[0]["mine"].as<bool>()) {
        co_return delete_site_result::not_creator;
    }
    if (rows[0]["used_by_others"].as<bool>()) {
        co_return delete_site_result::used_by_others;
    }
    co_return delete_site_result::deleted;
}

}  // namespace divingmap
