#pragma once

#include "http/Types.hpp"

#include <cstddef>
#include <cstdint>
#include <expected>
#include <optional>
#include <string_view>

namespace http {

/// @brief Default maximum permitted HTTP/1.1 header section size in bytes (`HTTP-001`, `REQ-001`).
/// @details Bounds memory consumption on malformed or oversized request headers (`RFC 9112 §3`).
inline constexpr std::size_t maxHeaderBytes { 16384 };

/// @brief Default maximum permitted HTTP/1.1 request body size in bytes (`HTTP-001`, `REQ-001`).
/// @details Bounds buffered payload allocation before JSON parsing (`REQ-004`).
inline constexpr std::size_t maxBodyBytes { static_cast<unsigned long>(4 * 1024 * 1024) };

/// @brief Recoverable HTTP/1.1 request parsing error codes (`REQ-001`, `REQ-004`, `HTTP-001`).
/// @details Returned via `std::expected<Request, ParseErrorCode>` without throwing exceptions.
/// @satisfies HTTP-001-01
enum class ParseErrorCode : std::uint8_t {
    Incomplete, ///< Header terminator or declared `Content-Length` bytes have not yet arrived.
    MalformedRequestLine, ///< Request line violates `METHOD SP request-target SP HTTP-version CRLF` (`RFC 9112 §3`).
    UnsupportedHttpVersion, ///< Version token is not `HTTP/1.1`.
    MalformedHeader, ///< Header line lacks `:` separator, has empty/invalid name, or contains bare CR/LF.
    HeaderSectionTooLarge, ///< Header block exceeded `maxHeaders`.
    InvalidContentLength, ///< `Content-Length` value is non-numeric or overflows `std::size_t`.
    ConflictingContentLength, ///< Multiple `Content-Length` headers disagree (`RFC 9112 §6.3`).
    BodyTooLarge, ///< Declared `Content-Length` or decoded chunked body exceeds `maxBody`.
    UnsupportedTransferEncoding, ///< Non-`chunked` `Transfer-Encoding`, duplicate TE, or TE+CL smuggling (`RFC 9112
                                 ///< §6.3`).
    MalformedChunkedBody ///< Invalid `Transfer-Encoding: chunked` framing, size line, or trailer (`RFC 9112 §7.1`).
};

/// @brief Recoverable `Authorization: Bearer` extraction error codes (`REQ-004`, `HTTP-002`).
/// @details Enforces `RFC 6750 §2.1` Bearer token syntax.
/// @satisfies HTTP-001-01
enum class BearerErrorCode : std::uint8_t {
    MissingHeader, ///< Request contains no `Authorization` header.
    InvalidScheme, ///< Authorization scheme is not case-insensitively `Bearer`.
    EmptyToken, ///< `Bearer` scheme is present with no token bytes.
    InvalidTokenCharacter ///< Token contains bytes outside `RFC 6750 §2.1` `b64token`.
};

/// @brief Incremental HTTP/1.1 framing inspection status for multi-packet socket reads (`REQ-001`, `HTTP-001`).
/// @details Allows transport servers to read across arbitrary TCP segment boundaries without
///          allocating parsed `Request` objects or waiting for bytes past an early framing error.
/// @satisfies HTTP-001-01
enum class FramingStatus : std::uint8_t {
    NeedMoreHeaders, ///< Header terminator (`\r\n\r\n`) has not yet arrived within `maxHeaders`.
    NeedMoreBody, ///< Headers are valid; additional bytes are required to reach `expectedTotalBytes`.
    Complete, ///< Full header block and declared `Content-Length` body bytes are buffered.
    Invalid ///< Framing or header syntax is definitively invalid; `error` carries the cause.
};

/// @brief Zero-allocation result returned by `inspectRequestFraming` (`REQ-001`, `HTTP-001`).
/// @satisfies HTTP-001-01
struct RequestFraming {
    FramingStatus status { FramingStatus::NeedMoreHeaders }; ///< Framing readiness classification.
    std::size_t expectedTotalBytes { 0 }; ///< Total bytes (headers + CRLFCRLF + body) when known.
    std::optional<ParseErrorCode> error { std::nullopt }; ///< Populated iff `status == FramingStatus::Invalid`.
};

/// @brief Inspects raw HTTP/1.1 bytes to guide incremental socket reads (`REQ-001`, `REQ-004`, `HTTP-001`).
/// @details Validates header framing, `Content-Length`, and `Transfer-Encoding` rejection without
///          heap allocation so oversized or malformed requests fail fast before body buffering.
/// @param[in] raw Accumulated raw HTTP/1.1 bytes received so far.
/// @param[in] maxHeaders Maximum permitted byte length of the header section.
/// @param[in] maxBody Maximum permitted `Content-Length` body size.
/// @return `RequestFraming` indicating whether to read more bytes, parse, or reject immediately.
/// @throws None (noexcept).
[[nodiscard]] RequestFraming inspectRequestFraming(
    std::string_view raw, std::size_t maxHeaders = maxHeaderBytes, std::size_t maxBody = maxBodyBytes) noexcept;

/// @brief Parses a single HTTP/1.1 request message (`REQ-001`, `REQ-004`, `HTTP-001`).
/// @details Enforces `METHOD SP target SP HTTP/1.1\r\n`, RFC 9110 header syntax, bounded header/body
///          sizes, strict `Content-Length` framing, and rejects `Transfer-Encoding`.
/// @param[in] raw Raw HTTP/1.1 request bytes.
/// @param[in] maxHeaders Maximum permitted byte length of the header section.
/// @param[in] maxBody Maximum permitted `Content-Length` body size.
/// @return Parsed `Request` on success, or `ParseErrorCode` on syntax/framing failure.
/// @throws std::bad_alloc when copying strings or headers fails.
[[nodiscard]] std::expected<Request, ParseErrorCode> parseRequest(
    std::string_view raw, std::size_t maxHeaders = maxHeaderBytes, std::size_t maxBody = maxBodyBytes);

/// @brief Extracts and validates an `Authorization: Bearer <token>` credential (`REQ-004`, `HTTP-002`).
/// @details Performs case-insensitive scheme matching (`Bearer`) and validates the token against
///          the `RFC 6750 §2.1` `b64token` character set (`[A-Za-z0-9\-._~+/]+=*`).
/// @param[in] request Parsed HTTP request whose headers are inspected.
/// @return View into the validated token bytes within `request`, or `BearerErrorCode`.
/// @throws None (noexcept).
[[nodiscard]] std::expected<std::string_view, BearerErrorCode> extractBearerToken(const Request& request) noexcept;

/// @brief Converts a `ParseErrorCode` enumerator to a human-readable diagnostic string.
/// @details Exhaustive `switch` with unreachable `default:` guard (`-Werror=switch`, `ISO/IEC 14882:2024`).
/// @param[in] code Parse error code.
/// @return Static string view describing the failure.
/// @throws None (noexcept).
[[nodiscard]] std::string_view describeParseError(ParseErrorCode code) noexcept;

/// @brief Converts a `BearerErrorCode` enumerator to a human-readable diagnostic string.
/// @details Exhaustive `switch` with unreachable `default:` guard (`-Werror=switch`, `ISO/IEC 14882:2024`).
/// @param[in] code Bearer error code.
/// @return Static string view describing the failure.
/// @throws None (noexcept).
[[nodiscard]] std::string_view describeBearerError(BearerErrorCode code) noexcept;

} // namespace http
