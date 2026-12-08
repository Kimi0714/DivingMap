/**
 * @file current_user.cpp
 * @brief Implementation of request authentication and of the process-wide token service.
 */
#include "auth/current_user.h"

#include <stdexcept>
#include <string>

#include <drogon/HttpAppFramework.h>

#include "http/responses.h"
#include "util/text.h"

namespace divingmap {

namespace {

/**
 * @brief Returns the storage for the process-wide token service.
 * @return Reference to the slot; empty until @ref init_token_service has been called.
 */
std::optional<token_service>& service_slot() {
    static std::optional<token_service> slot;
    return slot;
}

}  // namespace

/**
 * @brief Installs the single process-wide token service, replacing any previous one.
 * @param service Service to store.
 */
void init_token_service(token_service service) {
    service_slot().emplace(std::move(service));
}

/**
 * @brief Returns the process-wide token service.
 * @return Reference to the service installed by @ref init_token_service.
 * @throws std::logic_error When @ref init_token_service has not been called. The check also runs in release
 *         builds, where an assert would be compiled out and the access would be undefined behaviour.
 */
const token_service& get_token_service() {
    const auto& slot = service_slot();
    if (!slot.has_value()) {
        throw std::logic_error{"init_token_service has not been called"};
    }
    return *slot;
}

/**
 * @brief Extracts the token from the value of an `Authorization: Bearer <token>` header.
 * @param authorization_header Value of the `Authorization` header.
 * @return A view of the trimmed token. `std::nullopt` when the value does not start with `Bearer ` or
 *         the token is empty.
 */
std::optional<std::string_view> bearer_token(std::string_view authorization_header) {
    constexpr std::string_view prefix = "Bearer ";
    if (!authorization_header.starts_with(prefix)) {
        return std::nullopt;
    }
    const std::string_view token = trim(authorization_header.substr(prefix.size()));
    if (token.empty()) {
        return std::nullopt;
    }
    return token;
}

/**
 * @brief Authenticates a request for endpoints that require login.
 * @param request Incoming request.
 * @return The id of the current user on success. @ref auth_error::missing when there is no
 *         `Authorization` header, @ref auth_error::invalid when the header is malformed or the token
 *         fails verification.
 */
tl::expected<std::int64_t, auth_error> authenticate(const drogon::HttpRequestPtr& request) {
    const std::string& header = request->getHeader("authorization");
    if (header.empty()) {
        return tl::unexpected(auth_error::missing);
    }
    const auto token = bearer_token(header);
    if (!token) {
        return tl::unexpected(auth_error::invalid);
    }
    const auto user_id = get_token_service().verify(std::string{*token});
    if (!user_id) {
        return tl::unexpected(auth_error::invalid);
    }
    return *user_id;
}

/**
 * @brief Authenticates a request and confirms that the user still exists in the database.
 * @param request Incoming request.
 * @return The id of the current user on success. The error of @ref authenticate when that fails, or
 *         @ref auth_error::invalid when no user with that id exists.
 * @throws drogon::orm::DrogonDbException When the database query fails.
 */
drogon::Task<tl::expected<std::int64_t, auth_error>> authenticate_existing_user(drogon::HttpRequestPtr request) {
    const auto user_id = authenticate(request);
    if (!user_id) {
        co_return user_id;
    }

    const auto rows = co_await drogon::app().getDbClient()->execSqlCoro(
        "select 1 from users where id = $1::bigint", *user_id);
    if (rows.empty()) {
        co_return tl::unexpected(auth_error::invalid);
    }
    co_return user_id;
}

/**
 * @brief Authenticates a request for endpoints where login is optional.
 * @param request Incoming request.
 * @return On success the id of the current user, or an empty optional when no token was sent.
 *         @ref auth_error::invalid when a token was sent but is malformed or fails verification.
 */
tl::expected<std::optional<std::int64_t>, auth_error> authenticate_optional(const drogon::HttpRequestPtr& request) {
    const auto user_id = authenticate(request);
    if (user_id) {
        return std::optional{*user_id};
    }
    if (user_id.error() == auth_error::missing) {
        return std::optional<std::int64_t>{};
    }
    return tl::unexpected(user_id.error());
}

/**
 * @brief Builds the 401 response for an authentication failure.
 * @param error Reason for the failure. @ref auth_error::missing asks the user to log in; any other
 *        value tells the user that the login has expired.
 * @return A 401 Unauthorized JSON error response.
 */
drogon::HttpResponsePtr unauthorized_response(auth_error error) {
    return error_response(drogon::k401Unauthorized,
                          error == auth_error::missing ? "请先登录" : "登录已失效，请重新登录");
}

}  // namespace divingmap
