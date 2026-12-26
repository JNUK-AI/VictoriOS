#pragma once

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

/// @brief Reusable, project-agnostic HTTP/1.1 subset parser and response writer.
/// @details Isolated under `lib/http/` per `REQ-010` with zero dependencies on Herald headers
///          and zero third-party C/C++ libraries (`REQ-007`, `ISO/IEC 14882:2024`). Formal model
///          and requirements reside in `lib/http/model/` (`REQ-011`, `HTTP-001`..`HTTP-004`),
///          scoped strictly to Herald's `REQ-001`, `REQ-003`, and `REQ-004`.
namespace http {

/// @brief HTTP request method parsed from the HTTP/1.1 request line (`REQ-001`, `HTTP-001`).
/// @details Mirrors `HttpTypes::Method` in `lib/http/model/HttpModel.sysml` (`RFC 9110 §9`).
/// @satisfies HTTP-001-03
enum class Method : std::uint8_t {
    Get, ///< `GET` method (`RFC 9110 §9.3.1`).
    Post, ///< `POST` method (`RFC 9110 §9.3.3`).
    Put, ///< `PUT` method (`RFC 9110 §9.3.4`).
    Delete, ///< `DELETE` method (`RFC 9110 §9.3.5`).
    Options, ///< `OPTIONS` method (`RFC 9110 §9.3.7`, CORS preflight `REQ-017`).
    Other ///< Any other syntactically valid HTTP token method.
};

/// @brief HTTP status codes supported by Herald's OpenAI-compatible contract (`REQ-004`, `HTTP-003`).
/// @details Maps directly to `ValidStatuses` in `lib/http/model/HttpResponseCommit.tla`
///          (`RFC 9110 §15`, `RFC 6585 §4`).
/// @satisfies HTTP-001-03
enum class StatusCode : std::uint16_t {
    Ok                  = 200, ///< `RFC 9110 §15.3.1`: 200 OK.
    NoContent           = 204, ///< `RFC 9110 §15.3.5`: 204 No Content (CORS preflight `REQ-017`).
    BadRequest          = 400, ///< `RFC 9110 §15.5.1`: 400 Bad Request.
    Unauthorized        = 401, ///< `RFC 6750 §3.1` / `RFC 9110 §15.5.2`: 401 Unauthorized.
    NotFound            = 404, ///< `RFC 9110 §15.5.5`: 404 Not Found.
    MethodNotAllowed    = 405, ///< `RFC 9110 §15.5.6`: 405 Method Not Allowed.
    TooManyRequests     = 429, ///< `RFC 6585 §4`: 429 Too Many Requests.
    InternalServerError = 500 ///< `RFC 9110 §15.6.1`: 500 Internal Server Error.
};

/// @brief Single parsed HTTP/1.1 header field (`RFC 9110 §5`, `HTTP-001`).
/// @details Stores raw field name and trimmed field value in arrival order.
/// @satisfies HTTP-001-03
struct Header {
    std::string name; ///< Header field name (matched case-insensitively per `RFC 9110 §5.1`).
    std::string value; ///< Header field value with leading/trailing OWS trimmed.
};

/// @brief Parsed HTTP/1.1 request message (`REQ-001`, `HTTP-001`).
/// @details Holds request line components, parsed headers, and exact `Content-Length` body bytes.
/// @satisfies HTTP-001-03
struct Request {
    Method method { Method::Other }; ///< Parsed HTTP request method.
    std::string target; ///< Request target path (and optional query string).
    std::string version; ///< HTTP protocol version string (e.g., `"HTTP/1.1"`).
    std::vector<Header> headers; ///< Parsed request headers in wire order.
    std::string body; ///< Request body payload bytes.

    /// @brief Looks up the first header whose name matches `name` case-insensitively (`RFC 9110 §5.1`).
    /// @details Uses ASCII case folding so lookup is independent of process locale.
    /// @param[in] name Header field name to search for.
    /// @return Field value view when present, otherwise `std::nullopt`.
    /// @throws None (noexcept).
    [[nodiscard]] std::optional<std::string_view> findHeader(std::string_view name) const noexcept;
};

/// @brief Performs ASCII case-insensitive equality comparison (`RFC 9110 §5.1`, `RFC 6750 §2.1`).
/// @details Avoids locale-dependent `<cctype>` helpers.
/// @param[in] lhs First ASCII string view.
/// @param[in] rhs Second ASCII string view.
/// @return `true` when both views have equal length and ASCII-folded characters.
/// @throws None (noexcept).
[[nodiscard]] bool equalsIgnoreCaseAscii(std::string_view lhs, std::string_view rhs) noexcept;

/// @brief Maps a method token string to the `Method` enum (`REQ-001`, `HTTP-001`).
/// @details Exact case-sensitive comparison per `RFC 9110 §9.1`.
/// @param[in] token Raw method token from the HTTP request line.
/// @return Matching `Method`, or `Method::Other` for unrecognized tokens.
/// @throws None (noexcept).
[[nodiscard]] Method parseMethod(std::string_view token) noexcept;

/// @brief Returns the canonical uppercase token for a `Method` enumerator.
/// @details Exhaustive `switch` with unreachable `default:` guard (`-Werror=switch`, `ISO/IEC 14882:2024`).
/// @param[in] method Method enumerator.
/// @return Canonical HTTP method token string view.
/// @throws None (noexcept).
[[nodiscard]] std::string_view methodName(Method method) noexcept;

/// @brief Returns the canonical HTTP reason phrase for a `StatusCode` (`RFC 9110 §15`).
/// @details Exhaustive `switch` with unreachable `default:` guard (`-Werror=switch`, `ISO/IEC 14882:2024`).
/// @param[in] status HTTP status code enumerator.
/// @return Canonical reason phrase (for example, `"OK"`, `"Bad Request"`).
/// @throws None (noexcept).
[[nodiscard]] std::string_view reasonPhrase(StatusCode status) noexcept;

/// @brief Reports whether an HTTP/1.1 request permits persistent connection reuse (`RFC 9112 §9.3`, `REQ-017`).
/// @details Returns `true` for `HTTP/1.1` unless any `Connection` header lists the case-insensitive
///          comma-separated token `"close"`.
/// @param[in] request Parsed HTTP request.
/// @return `true` when the connection can remain open after the response.
/// @throws None (noexcept).
[[nodiscard]] bool wantsKeepAlive(const Request& request) noexcept;

} // namespace http
