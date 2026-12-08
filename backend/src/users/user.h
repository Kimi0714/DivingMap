/**
 * @file user.h
 * @brief User account data type and its JSON serialization.
 */
#ifndef DIVINGMAP_USERS_USER_H
#define DIVINGMAP_USERS_USER_H

#include <cstdint>
#include <string>

#include <json/json.h>

namespace divingmap {

/**
 * @brief Public information about a user account.
 */
struct user_account {
    std::int64_t id{};     ///< Database id.
    std::string email;     ///< Normalized e-mail address.
    std::string nickname;  ///< Display name.
};

/**
 * @brief Converts a user account to JSON.
 * @param user Account to convert.
 * @return A JSON object with the fields `id`, `email` and `nickname`.
 */
inline Json::Value to_json(const user_account& user) {
    Json::Value json;
    json["id"] = static_cast<Json::Int64>(user.id);
    json["email"] = user.email;
    json["nickname"] = user.nickname;
    return json;
}

}  // namespace divingmap

#endif  // DIVINGMAP_USERS_USER_H
