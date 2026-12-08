/**
 * @file user_repository.h
 * @brief Database access for user accounts.
 *
 * All functions are coroutines and take their parameters by value, so that nothing dangles while a
 * coroutine is suspended.
 */
#ifndef DIVINGMAP_USERS_USER_REPOSITORY_H
#define DIVINGMAP_USERS_USER_REPOSITORY_H

#include <cstdint>
#include <optional>
#include <string>

#include <drogon/orm/DbClient.h>
#include <drogon/utils/coroutine.h>

#include "users/user.h"

namespace divingmap {

/**
 * @brief A user account together with its stored password hash, as needed for login.
 */
struct user_with_password_hash {
    user_account user;          ///< The account.
    std::string password_hash;  ///< Hash string in the format produced by @ref hash_password.
};

/**
 * @brief Creates a user.
 * @param db Database client.
 * @param email Normalized e-mail address.
 * @param password_hash Hash string produced by @ref hash_password.
 * @param nickname Display name.
 * @return The new account on success. `std::nullopt` when the e-mail address is already registered.
 * @throws drogon::orm::DrogonDbException When the insert fails.
 */
drogon::Task<std::optional<user_account>> insert_user(drogon::orm::DbClientPtr db, std::string email,
                                              std::string password_hash, std::string nickname);

/**
 * @brief Finds a user and the stored password hash by e-mail address.
 * @param db Database client.
 * @param email Normalized e-mail address.
 * @return The account and its password hash, or `std::nullopt` when no such user exists.
 * @throws drogon::orm::DrogonDbException When the query fails.
 */
drogon::Task<std::optional<user_with_password_hash>> find_user_by_email(drogon::orm::DbClientPtr db, std::string email);

/**
 * @brief The numbers shown in a user's profile.
 */
struct user_stats {
    std::int64_t visited_sites{};  ///< Number of dive sites marked as visited.
    std::int64_t posts{};          ///< Number of trip posts written (public and private both count).
    std::int64_t created_sites{};  ///< Number of dive sites created.
};

/**
 * @brief Counts the visited sites, trip posts and created sites of a user.
 * @param db Database client.
 * @param user_id Id of the user.
 * @return The counts; all zero when the user does not exist.
 * @throws drogon::orm::DrogonDbException When the query fails.
 */
drogon::Task<user_stats> find_user_stats(drogon::orm::DbClientPtr db, std::int64_t user_id);

/**
 * @brief Finds a user by id.
 * @param db Database client.
 * @param id Id of the user.
 * @return The account, or `std::nullopt` when no such user exists.
 * @throws drogon::orm::DrogonDbException When the query fails.
 */
drogon::Task<std::optional<user_account>> find_user_by_id(drogon::orm::DbClientPtr db, std::int64_t id);

}  // namespace divingmap

#endif  // DIVINGMAP_USERS_USER_REPOSITORY_H
