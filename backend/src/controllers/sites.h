/**
 * @file sites.h
 * @brief Route registration for the dive site endpoints.
 */
#ifndef DIVINGMAP_CONTROLLERS_SITES_H
#define DIVINGMAP_CONTROLLERS_SITES_H

namespace divingmap {

/**
 * @brief Registers the routes GET and POST /api/sites, GET /api/sites/clusters, DELETE /api/sites/{id},
 *        and PUT and DELETE /api/sites/{id}/visit.
 * @note Call it before the server starts running.
 */
void register_site_routes();

}  // namespace divingmap

#endif  // DIVINGMAP_CONTROLLERS_SITES_H
