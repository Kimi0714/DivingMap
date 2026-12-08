/**
 * @file auth.h
 * @brief Route registration for the authentication endpoints.
 */
#ifndef DIVINGMAP_CONTROLLERS_AUTH_H
#define DIVINGMAP_CONTROLLERS_AUTH_H

namespace divingmap {

/**
 * @brief Registers the routes POST /api/auth/register, POST /api/auth/login, GET /api/auth/me and
 *        GET /api/auth/me/stats.
 * @note Call it before the server starts running.
 */
void register_auth_routes();

}  // namespace divingmap

#endif  // DIVINGMAP_CONTROLLERS_AUTH_H
