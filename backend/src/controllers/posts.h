/**
 * @file posts.h
 * @brief Route registration for the trip post, upload and discover endpoints.
 */
#ifndef DIVINGMAP_CONTROLLERS_POSTS_H
#define DIVINGMAP_CONTROLLERS_POSTS_H

namespace divingmap {

/**
 * @brief Registers the routes POST /api/uploads/presign, POST /api/posts, GET /api/sites/{id}/posts,
 *        GET /api/discover and DELETE /api/posts/{id}.
 * @note Call it before the server starts running.
 */
void register_post_routes();

}  // namespace divingmap

#endif  // DIVINGMAP_CONTROLLERS_POSTS_H
