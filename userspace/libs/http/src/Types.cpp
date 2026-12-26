// REQ-001, REQ-004, REQ-007, REQ-010, REQ-011 / HTTP-001, HTTP-003.
#include "http/Types.hpp"

#include <utility>

namespace http {

namespace {

/// @brief Lowercases a single ASCII byte without consulting the global C locale.
/// @details Used for HTTP header field name and Bearer scheme comparisons (`RFC 9110 §5.1`).
/// @param[in] ch Input byte.
/// @return Lowercase ASCII byte when `ch` is in `A..Z`, otherwise `ch`.
/// @throws None (noexcept).
/// @satisfies HTTP-001-04
[[nodiscard]] unsigned char toLowerAscii(unsigned char ch) noexcept
{
    if ((ch >= 'A') && (ch <= 'Z'))
        return static_cast<unsigned char>(ch + ('a' - 'A'));
    return ch;
}

/// @brief Trims leading and trailing ASCII optional whitespace from a token.
/// @param[in] token Raw header token slice.
/// @return Trimmed token view.
/// @throws None (noexcept).
/// @satisfies HTTP-001-04
[[nodiscard]] std::string_view trimAsciiOws(std::string_view token) noexcept
{
    while (!token.empty() && ((token.front() == ' ') || (token.front() == '\t')))
        token.remove_prefix(1);
    while (!token.empty() && ((token.back() == ' ') || (token.back() == '\t')))
        token.remove_suffix(1);
    return token;
}

/// @brief Checks whether a `Connection` header value lists the `close` token.
/// @param[in] headerValue Raw `Connection` header field value.
/// @return `true` when the `close` token appears, otherwise `false`.
/// @throws None (noexcept).
/// @satisfies HTTP-001-04
[[nodiscard]] bool connectionHeaderRequestsClose(std::string_view headerValue) noexcept
{
    std::string_view remaining = headerValue;
    while (!remaining.empty()) {
        const std::size_t comma = remaining.find(',');
        const std::string_view token
            = trimAsciiOws((comma == std::string_view::npos) ? remaining : remaining.substr(0, comma));
        if (equalsIgnoreCaseAscii(token, "close"))
            return true;
        if (comma == std::string_view::npos)
            break;
        remaining.remove_prefix(comma + 1);
    }
    return false;
}

} // namespace

/// @satisfies HTTP-001-04
bool equalsIgnoreCaseAscii(std::string_view lhs, std::string_view rhs) noexcept
{
    if (lhs.size() != rhs.size())
        return false;
    for (std::size_t i = 0; i < lhs.size(); ++i) {
        if (toLowerAscii(static_cast<unsigned char>(lhs[i])) != toLowerAscii(static_cast<unsigned char>(rhs[i])))
            return false;
    }
    return true;
}

std::optional<std::string_view> Request::findHeader(std::string_view name) const noexcept
{
    for (const Header& header : headers) {
        if (equalsIgnoreCaseAscii(header.name, name))
            return header.value;
    }
    return std::nullopt;
}

/// @satisfies HTTP-001-04
Method parseMethod(std::string_view token) noexcept
{
    if (token == "GET")
        return Method::Get;
    if (token == "POST")
        return Method::Post;
    if (token == "PUT")
        return Method::Put;
    if (token == "DELETE")
        return Method::Delete;
    if (token == "OPTIONS")
        return Method::Options;
    return Method::Other;
}

/// @satisfies HTTP-001-04
std::string_view methodName(Method method) noexcept
{
    switch (method) {
    case Method::Get:
        return "GET";
    case Method::Post:
        return "POST";
    case Method::Put:
        return "PUT";
    case Method::Delete:
        return "DELETE";
    case Method::Options:
        return "OPTIONS";
    case Method::Other:
        return "OTHER";
    // misra-cpp23-exempt: MISRA-M23-026 (std-byteswap-unreachable) - case terminates explicitly
    default:
        std::unreachable();
    }
}

/// @satisfies HTTP-001-04
std::string_view reasonPhrase(StatusCode status) noexcept
{
    switch (status) {
    case StatusCode::Ok:
        return "OK";
    case StatusCode::NoContent:
        return "No Content";
    case StatusCode::BadRequest:
        return "Bad Request";
    case StatusCode::Unauthorized:
        return "Unauthorized";
    case StatusCode::NotFound:
        return "Not Found";
    case StatusCode::MethodNotAllowed:
        return "Method Not Allowed";
    case StatusCode::TooManyRequests:
        return "Too Many Requests";
    case StatusCode::InternalServerError:
        return "Internal Server Error";
    // misra-cpp23-exempt: MISRA-M23-026 (std-byteswap-unreachable) - case terminates explicitly
    default:
        std::unreachable();
    }
}

/// @satisfies HTTP-001-04
bool wantsKeepAlive(const Request& request) noexcept
{
    if (request.version != "HTTP/1.1")
        return false;
    for (const Header& header : request.headers) {
        if (equalsIgnoreCaseAscii(header.name, "Connection") && connectionHeaderRequestsClose(header.value))
            return false;
    }
    return true;
}

} // namespace http
