/**
 * @file current_user.h
 * @brief Identifies the user who sent a request from its `Authorization` header.
 *
 * Holds the process-wide @ref divingmap::token_service and offers one authentication function per kind
 * of endpoint: login required, login required with a database check, and login optional.
 */
#ifndef DIVINGMAP_AUTH_CURRENT_USER_H
#define DIVINGMAP_AUTH_CURRENT_USER_H

#include <cstdint>
#include <optional>
#include <string_view>

#include <drogon/HttpRequest.h>
#include <drogon/HttpResponse.h>
#include <drogon/utils/coroutine.h>
#include <tl/expected.hpp>

#include "auth/token.h"

namespace divingmap {

/**
 * @brief Installs the single process-wide @ref token_service.
 *
 * Called once in `main` before the server starts.
 *
 * @param service Service to store.
 */
void init_token_service(token_service service);

/**
 * @brief Returns the process-wide @ref token_service.
 * @return Reference to the service installed by @ref init_token_service.
 * @note @ref init_token_service must have been called first; this is checked with an assertion only.
 */
const token_service& get_token_service();

/**
 * @brief Reason why a request could not be authenticated.
 */
enum class auth_error {
    missing,  ///< The request carried no token.
    invalid,  ///< The request carried a token, but it is invalid or has expired.
};

/**
 * @brief Extracts the token from the value of an `Authorization: Bearer <token>` header.
 * @param authorization_header Value of the `Authorization` header.
 * @return A view of the token inside `authorization_header`. `std::nullopt` when the value does not
 *         start with `Bearer ` or the token is empty.
 */
std::optional<std::string_view> bearer_token(std::string_view authorization_header);

/**
 * @brief Authenticates a request for endpoints that require login.
 * @param request Incoming request.
 * @return The id of the current user on success. @ref auth_error::missing when there is no
 *         `Authorization` header, @ref auth_error::invalid when the header is malformed or the token
 *         fails verification.
 */
tl::expected<std::int64_t, auth_error> authenticate(const drogon::HttpRequestPtr& request);

/**
 * @brief Authenticates a request for endpoints that write to the database.
 *
 * Does what @ref authenticate does and additionally confirms that the user still exists. A token keeps
 * passing signature verification for its whole lifetime, even after the user has been deleted; without
 * this check the later insert would hit the foreign key constraint and turn into a 500 response.
 *
 * @param request Incoming request.
 * @return The id of the current user on success. The error of @ref authenticate when that fails, or
 *         @ref auth_error::invalid when no user with that id exists.
 * @throws drogon::orm::DrogonDbException When the database query fails.
 */
drogon::Task<tl::expected<std::int64_t, auth_error>> authenticate_existing_user(drogon::HttpRequestPtr request);

/**
 * @brief Authenticates a request for endpoints where login is optional.
 *
 * A request without a token is treated as anonymous. A request with an invalid token is still an error,
 * so that the frontend notices an expired token promptly.
 *
 * @param request Incoming request.
 * @return On success the id of the current user, or an empty optional for an anonymous request.
 *         @ref auth_error::invalid when a token was sent but is malformed or fails verification.
 */
tl::expected<std::optional<std::int64_t>, auth_error> authenticate_optional(const drogon::HttpRequestPtr& request);

/**
 * @brief Builds the 401 response for an authentication failure.
 * @param error Reason for the failure; selects the message shown to the user.
 * @return A 401 Unauthorized JSON error response.
 */
drogon::HttpResponsePtr unauthorized_response(auth_error error);

}  // namespace divingmap

#endif  // DIVINGMAP_AUTH_CURRENT_USER_H
