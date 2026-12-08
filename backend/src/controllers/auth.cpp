/**
 * @file auth.cpp
 * @brief Handlers of the authentication endpoints: registration, login and the current user.
 */
#include "controllers/auth.h"

#include <drogon/drogon.h>

#include "auth/credentials.h"
#include "auth/current_user.h"
#include "auth/password.h"
#include "http/responses.h"
#include "users/user_repository.h"
#include "util/blocking.h"

namespace divingmap {

namespace {

/**
 * @brief Builds the response for a successful login or registration.
 *
 * Both return the same structure: a token plus the user information.
 *
 * @param user Account that logged in or was just created.
 * @param status HTTP status code of the response.
 * @return A JSON response of the form `{"token": "...", "user": {...}}`, with a newly issued token.
 */
drogon::HttpResponsePtr session_response(const user_account& user, drogon::HttpStatusCode status) {
    Json::Value body;
    body["token"] = get_token_service().issue(user.id);
    body["user"] = to_json(user);

    auto response = drogon::HttpResponse::newHttpJsonResponse(body);
    response->setStatusCode(status);
    return response;
}

/**
 * @brief Returns a password hash that matches no real password.
 *
 * When the user does not exist, a hash is still computed against this value, so that the response times
 * for "unknown e-mail address" and "wrong password" are close and an attacker gets no hint about whether
 * an e-mail address is registered.
 *
 * @return Reference to the hash of a random string, computed once on first use.
 * @throws std::runtime_error When the hash cannot be computed on first use.
 */
const std::string& dummy_password_hash() {
    static const std::string hash = hash_password(random_hex(16));
    return hash;
}

/**
 * @brief Handles POST /api/auth/register: creates an account and logs it in.
 *
 * Request body: `{"email": "...", "password": "...", "nickname": "..."}`; `nickname` is optional.
 *
 * @param request Incoming request.
 * @return 201 with a token and the user on success; 400 when the body is not JSON or fails validation;
 *         409 when the e-mail address is already registered.
 * @throws drogon::orm::DrogonDbException When the database statement fails.
 */
drogon::Task<drogon::HttpResponsePtr> register_user(drogon::HttpRequestPtr request) {
    const auto body = request->getJsonObject();
    if (!body) {
        co_return error_response(drogon::k400BadRequest, "请求体必须是 JSON");
    }
    auto registration = parse_registration(*body);
    if (!registration) {
        co_return error_response(drogon::k400BadRequest, registration.error());
    }

    // Password hashing is slow, so compute it on the thread pool; meanwhile the event loop can keep
    // handling other requests.
    std::string password_hash = co_await run_blocking([&] { return hash_password(registration->password); });

    const auto user = co_await insert_user(drogon::app().getDbClient(), std::move(registration->email),
                                           std::move(password_hash), std::move(registration->nickname));
    if (!user) {
        co_return error_response(drogon::k409Conflict, "这个邮箱已经注册过了");
    }
    co_return session_response(*user, drogon::k201Created);
}

/**
 * @brief Handles POST /api/auth/login: verifies the credentials and issues a token.
 *
 * Request body: `{"email": "...", "password": "..."}`.
 *
 * @param request Incoming request.
 * @return 200 with a token and the user on success; 400 when the body is not JSON or fails validation;
 *         401 when the e-mail address is unknown or the password is wrong (the two cases are not
 *         distinguished).
 * @throws drogon::orm::DrogonDbException When the database query fails.
 */
drogon::Task<drogon::HttpResponsePtr> login(drogon::HttpRequestPtr request) {
    const auto body = request->getJsonObject();
    if (!body) {
        co_return error_response(drogon::k400BadRequest, "请求体必须是 JSON");
    }
    const auto credentials = parse_login(*body);
    if (!credentials) {
        co_return error_response(drogon::k400BadRequest, credentials.error());
    }

    const auto found = co_await find_user_by_email(drogon::app().getDbClient(), credentials->email);

    const bool password_ok = co_await run_blocking([&] {
        return verify_password(found ? found->password_hash : dummy_password_hash(), credentials->password);
    });
    if (!found || !password_ok) {
        co_return error_response(drogon::k401Unauthorized, "邮箱或密码错误");
    }
    co_return session_response(found->user, drogon::k200OK);
}

/**
 * @brief Handles GET /api/auth/me: returns the account of the logged-in user.
 * @param request Incoming request; login is required.
 * @return 200 with the user as JSON; 401 when the request is not authenticated or the user no longer
 *         exists.
 * @throws drogon::orm::DrogonDbException When the database query fails.
 */
drogon::Task<drogon::HttpResponsePtr> me(drogon::HttpRequestPtr request) {
    const auto user_id = authenticate(request);
    if (!user_id) {
        co_return unauthorized_response(user_id.error());
    }

    const auto user = co_await find_user_by_id(drogon::app().getDbClient(), *user_id);
    if (!user) {
        // The token is valid, but the user has been deleted.
        co_return unauthorized_response(auth_error::invalid);
    }
    co_return drogon::HttpResponse::newHttpJsonResponse(to_json(*user));
}

/**
 * @brief Handles GET /api/auth/me/stats: returns how many dive sites the current user has visited, how
 *        many trip posts they have written and how many dive sites they have created.
 * @param request Incoming request; login is required.
 * @return 200 with `{"visited_sites": n, "posts": n, "created_sites": n}`; 401 when the request is not
 *         authenticated.
 * @throws drogon::orm::DrogonDbException When the database query fails.
 */
drogon::Task<drogon::HttpResponsePtr> my_stats(drogon::HttpRequestPtr request) {
    const auto user_id = authenticate(request);
    if (!user_id) {
        co_return unauthorized_response(user_id.error());
    }

    const user_stats stats = co_await find_user_stats(drogon::app().getDbClient(), *user_id);

    Json::Value body;
    body["visited_sites"] = static_cast<Json::Int64>(stats.visited_sites);
    body["posts"] = static_cast<Json::Int64>(stats.posts);
    body["created_sites"] = static_cast<Json::Int64>(stats.created_sites);
    co_return drogon::HttpResponse::newHttpJsonResponse(body);
}

}  // namespace

/**
 * @brief Registers the routes POST /api/auth/register, POST /api/auth/login, GET /api/auth/me and
 *        GET /api/auth/me/stats.
 */
void register_auth_routes() {
    drogon::app().registerHandler("/api/auth/register", &register_user, {drogon::Post});
    drogon::app().registerHandler("/api/auth/login", &login, {drogon::Post});
    drogon::app().registerHandler("/api/auth/me", &me, {drogon::Get});
    drogon::app().registerHandler("/api/auth/me/stats", &my_stats, {drogon::Get});
}

}  // namespace divingmap
