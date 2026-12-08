/**
 * @file health.h
 * @brief Route registration for the health check endpoint.
 */
#ifndef DIVINGMAP_CONTROLLERS_HEALTH_H
#define DIVINGMAP_CONTROLLERS_HEALTH_H

namespace divingmap {

/**
 * @brief Registers the route GET /api/health.
 * @note Call it before the server starts running.
 */
void register_health_routes();

}  // namespace divingmap

#endif  // DIVINGMAP_CONTROLLERS_HEALTH_H
