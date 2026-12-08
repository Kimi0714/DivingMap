/**
 * @file responses.cpp
 * @brief Implementation of the shared HTTP response helpers.
 */
#include "http/responses.h"

#include <string>

namespace divingmap {

/**
 * @brief Builds the uniform error response, a JSON body of the form `{"error": "..."}`.
 * @param status HTTP status code of the response.
 * @param message Error message placed in the `error` field.
 * @return The JSON response with the given status code.
 */
drogon::HttpResponsePtr error_response(drogon::HttpStatusCode status, std::string_view message) {
    Json::Value body;
    body["error"] = std::string{message};

    auto response = drogon::HttpResponse::newHttpJsonResponse(body);
    response->setStatusCode(status);
    return response;
}

}  // namespace divingmap
