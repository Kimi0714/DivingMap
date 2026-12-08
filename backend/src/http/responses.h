/**
 * @file responses.h
 * @brief Helpers for building HTTP responses shared by all controllers.
 */
#ifndef DIVINGMAP_HTTP_RESPONSES_H
#define DIVINGMAP_HTTP_RESPONSES_H

#include <string_view>

#include <drogon/HttpResponse.h>

namespace divingmap {

/**
 * @brief Builds the uniform error response, a JSON body of the form `{"error": "..."}`.
 * @param status HTTP status code of the response.
 * @param message Error message placed in the `error` field.
 * @return The JSON response with the given status code.
 */
drogon::HttpResponsePtr error_response(drogon::HttpStatusCode status, std::string_view message);

}  // namespace divingmap

#endif  // DIVINGMAP_HTTP_RESPONSES_H
