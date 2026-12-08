/**
 * @file user_repository.cpp
 * @brief SQL statements and row mapping for user accounts.
 */
#include "users/user_repository.h"

namespace divingmap {

namespace {

/**
 * @brief Builds a user account from a result row.
 * @param row Row with the columns `id`, `email` and `nickname`.
 * @return The user account.
 */
user_account user_from_row(const drogon::orm::Row& row) {
    return user_account{
        .id = row["id"].as<std::int64_t>(),
        .email = row["email"].as<std::string>(),
        .nickname = row["nickname"].as<std::string>(),
    };
}

}  // namespace

/**
 * @brief Creates a user.
 * @param db Database client.
 * @param email Normalized e-mail address.
 * @param password_hash Hash string of the password.
 * @param nickname Display name.
 * @return The new account on success. `std::nullopt` when the e-mail address is already registered.
 * @throws drogon::orm::DrogonDbException When the insert fails.
 */
drogon::Task<std::optional<user_account>> insert_user(drogon::orm::DbClientPtr db, std::string email,
                                              std::string password_hash, std::string nickname) {
    // Use "on conflict do nothing" instead of "select first, then insert": when two requests register
    // the same e-mail address at the same time, the unique constraint of the database guarantees that
    // only one succeeds, and the other one gets an empty result.
    const auto rows = co_await db->execSqlCoro(
        "insert into users (email, password_hash, nickname) values ($1, $2, $3) "
        "on conflict (email) do nothing returning id, email, nickname",
        email, password_hash, nickname);

    if (rows.empty()) {
        co_return std::nullopt;
    }
    co_return user_from_row(rows[0]);
}

/**
 * @brief Finds a user and the stored password hash by e-mail address.
 * @param db Database client.
 * @param email Normalized e-mail address.
 * @return The account and its password hash, or `std::nullopt` when no such user exists.
 * @throws drogon::orm::DrogonDbException When the query fails.
 */
drogon::Task<std::optional<user_with_password_hash>> find_user_by_email(drogon::orm::DbClientPtr db, std::string email) {
    const auto rows =
        co_await db->execSqlCoro("select id, email, nickname, password_hash from users where email = $1", email);

    if (rows.empty()) {
        co_return std::nullopt;
    }
    co_return user_with_password_hash{
        .user = user_from_row(rows[0]),
        .password_hash = rows[0]["password_hash"].as<std::string>(),
    };
}

/**
 * @brief Finds a user by id.
 * @param db Database client.
 * @param id Id of the user.
 * @return The account, or `std::nullopt` when no such user exists.
 * @throws drogon::orm::DrogonDbException When the query fails.
 */
drogon::Task<std::optional<user_account>> find_user_by_id(drogon::orm::DbClientPtr db, std::int64_t id) {
    const auto rows = co_await db->execSqlCoro("select id, email, nickname from users where id = $1::bigint", id);

    if (rows.empty()) {
        co_return std::nullopt;
    }
    co_return user_from_row(rows[0]);
}

/**
 * @brief Counts the visited sites, trip posts and created sites of a user.
 * @param db Database client.
 * @param user_id Id of the user.
 * @return The counts; all zero when the user does not exist.
 * @throws drogon::orm::DrogonDbException When the query fails.
 */
drogon::Task<user_stats> find_user_stats(drogon::orm::DbClientPtr db, std::int64_t user_id) {
    // Three unrelated counts, put into one statement as scalar subqueries to save two round trips.
    const auto rows = co_await db->execSqlCoro(
        "select (select count(*) from visits where user_id = $1::bigint) as visited_sites,"
        "       (select count(*) from posts where user_id = $1::bigint) as posts,"
        "       (select count(*) from dive_sites where created_by = $1::bigint) as created_sites",
        user_id);

    co_return user_stats{
        .visited_sites = rows[0]["visited_sites"].as<std::int64_t>(),
        .posts = rows[0]["posts"].as<std::int64_t>(),
        .created_sites = rows[0]["created_sites"].as<std::int64_t>(),
    };
}

}  // namespace divingmap
