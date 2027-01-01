// REQ-003, REQ-004, REQ-007, REQ-010, REQ-011 / HTTP-003.
#include "http/ResponseWriter.hpp"

#include <utility>

namespace http {

namespace {

/// @brief Validates that an extra response header name is a non-empty RFC 9110 `tchar` token.
/// @param[in] name Header field name.
/// @return `true` when valid, otherwise `false`.
/// @throws None (noexcept).
/// @satisfies HTTP-003-02
[[nodiscard]] bool isValidHeaderName(std::string_view name) noexcept
{
    if (name.empty())
        return false;
    static constexpr std::string_view kTokenPunct { "!#$%&'*+-.^_`|~" };
    for (const char raw : name) {
        const unsigned char ch = static_cast<unsigned char>(raw);
        const bool isAlphaNum
            = ((ch >= '0') && (ch <= '9')) || ((ch >= 'a') && (ch <= 'z')) || ((ch >= 'A') && (ch <= 'Z'));
        if (!isAlphaNum && (kTokenPunct.find(raw) == std::string_view::npos))
            return false;
    }
    return true;
}

/// @brief Returns `true` when `value` contains no `NUL` or disallowed ASCII control characters.
/// @param[in] value Header field value bytes.
/// @return `true` when safe to emit in an HTTP/1.1 header line.
/// @throws None (noexcept).
/// @satisfies HTTP-003-02
[[nodiscard]] bool isValidHeaderValue(std::string_view value) noexcept
{
    for (const char ch : value) {
        const auto b = static_cast<unsigned char>(ch);
        if (((b < 0x20U) && (b != '\t')) || (b == 0x7FU))
            return false;
    }
    return true;
}

/// @brief Case-insensitive ASCII equality helper for reserved header checks.
/// @param[in] lhs First header name.
/// @param[in] rhs Second header name.
/// @return `true` when equal ignoring ASCII letter case.
/// @throws None (noexcept).
/// @satisfies HTTP-003-02
[[nodiscard]] bool headerEqualsIgnoreCase(std::string_view lhs, std::string_view rhs) noexcept
{
    if (lhs.size() != rhs.size())
        return false;
    for (std::size_t i = 0U; i < lhs.size(); ++i) {
        auto a = static_cast<unsigned char>(lhs[i]);
        auto b = static_cast<unsigned char>(rhs[i]);
        if ((a >= 'A') && (a <= 'Z'))
            a = static_cast<unsigned char>(a + ('a' - 'A'));
        if ((b >= 'A') && (b <= 'Z'))
            b = static_cast<unsigned char>(b + ('a' - 'A'));
        if (a != b)
            return false;
    }
    return true;
}

/// @brief Returns `true` when `name` is owned by `ResponseWriter` framing and must not appear in `extraHeaders`.
/// @param[in] name Candidate header name.
/// @param[in] blockCacheControl True when committing `text/event-stream` headers.
/// @return `true` when `name` is reserved.
/// @throws None (noexcept).
/// @satisfies HTTP-003-02
[[nodiscard]] bool isReservedHeader(std::string_view name, bool blockCacheControl) noexcept
{
    return headerEqualsIgnoreCase(name, "Content-Length") || headerEqualsIgnoreCase(name, "Transfer-Encoding")
        || headerEqualsIgnoreCase(name, "Connection") || headerEqualsIgnoreCase(name, "Content-Type")
        || (blockCacheControl && headerEqualsIgnoreCase(name, "Cache-Control"));
}

/// @brief Validates and appends `extraHeaders` to an HTTP response header buffer.
/// @param[in,out] out Serialised response buffer.
/// @param[in] extraHeaders Headers to validate and emit.
/// @param[in] blockCacheControl True when committing `text/event-stream` headers.
/// @return `true` on success, `false` when any header name/value is invalid.
/// @throws std::bad_alloc when growing `out` fails.
/// @satisfies HTTP-003-02
[[nodiscard]] bool appendValidatedHeaders(
    std::string& out, std::span<const Header> extraHeaders, bool blockCacheControl = false)
{
    for (const Header& header : extraHeaders) {
        if (!isValidHeaderName(header.name) || isReservedHeader(header.name, blockCacheControl)
            || !isValidHeaderValue(header.value))
            return false;
        out.append(header.name);
        out.append(": ");
        out.append(header.value);
        out.append("\r\n");
    }
    return true;
}

} // namespace

std::expected<std::string, WriteErrorCode> ResponseWriter::writeResponse(StatusCode status,
    std::string_view contentType, std::string_view body, std::span<const Header> extraHeaders, bool keepAlive)
{
    // RFC 9112 §6 / NoErrorAfterSSECommitInv / HTTP-003: forbid writing a status response
    // once headers have been committed or the writer has been closed.
    if (m_state == WriterState::Committed)
        return std::unexpected(WriteErrorCode::AlreadyCommitted);
    if (m_state == WriterState::Closed)
        return std::unexpected(WriteErrorCode::AlreadyClosed);

    if (!isValidHeaderValue(contentType))
        return std::unexpected(WriteErrorCode::InvalidHeaderValue);

    std::string out;
    out.append("HTTP/1.1 ");
    out.append(std::to_string(static_cast<std::uint16_t>(status)));
    out.push_back(' ');
    out.append(reasonPhrase(status));
    out.append("\r\n");
    if (status != StatusCode::NoContent) {
        out.append("Content-Type: ");
        out.append(contentType);
        out.append("\r\nContent-Length: ");
        out.append(std::to_string(body.size()));
        out.append("\r\n");
    } else if (!contentType.empty()) {
        out.append("Content-Type: ");
        out.append(contentType);
        out.append("\r\n");
    }
    // else: intentionally unhandled
    if (!appendValidatedHeaders(out, extraHeaders, true))
        return std::unexpected(WriteErrorCode::InvalidHeaderValue);
    out.append(keepAlive ? "Connection: keep-alive\r\n\r\n" : "Connection: close\r\n\r\n");
    if (status != StatusCode::NoContent)
        out.append(body);

    m_state            = WriterState::Closed;
    m_headersCommitted = true;
    m_committedStatus  = status;
    return out;
}

std::expected<std::string, WriteErrorCode> ResponseWriter::commitEventStreamHeaders(
    std::span<const Header> extraHeaders)
{
    // HttpResponseCommit.tla (CommitStreamHeaders) / StreamAlways200Inv:
    // commit HTTP 200 text/event-stream irreversibly before any SSE chunk is written.
    if (m_state == WriterState::Committed)
        return std::unexpected(WriteErrorCode::AlreadyCommitted);
    if (m_state == WriterState::Closed)
        return std::unexpected(WriteErrorCode::AlreadyClosed);

    std::string out("HTTP/1.1 200 OK\r\n"
                    "Content-Type: text/event-stream\r\n"
                    "Cache-Control: no-cache\r\n");
    if (!appendValidatedHeaders(out, extraHeaders, true))
        return std::unexpected(WriteErrorCode::InvalidHeaderValue);
    out.append("Connection: close\r\n\r\n");

    m_state            = WriterState::Committed;
    m_headersCommitted = true;
    m_committedStatus  = StatusCode::Ok;
    return out;
}

std::expected<std::string_view, WriteErrorCode> ResponseWriter::writeStreamChunk(std::string_view chunk) const noexcept
{
    if (m_state == WriterState::Open)
        return std::unexpected(WriteErrorCode::NotCommitted);
    if (m_state == WriterState::Closed)
        return std::unexpected(WriteErrorCode::AlreadyClosed);
    return chunk;
}

std::expected<void, WriteErrorCode> ResponseWriter::closeStream() noexcept
{
    if (m_state == WriterState::Open)
        return std::unexpected(WriteErrorCode::NotCommitted);
    if (m_state == WriterState::Closed)
        return std::unexpected(WriteErrorCode::AlreadyClosed);
    m_state = WriterState::Closed;
    return {};
}

/// @satisfies HTTP-003-02
std::string_view describeWriteError(WriteErrorCode code) noexcept
{
    switch (code) {
    case WriteErrorCode::AlreadyCommitted:
        return "HTTP response headers have already been committed";
    case WriteErrorCode::NotCommitted:
        return "HTTP response headers have not yet been committed";
    case WriteErrorCode::AlreadyClosed:
        return "HTTP response writer is already closed";
    case WriteErrorCode::InvalidHeaderValue:
        return "HTTP header value must not contain CR or LF characters";
    // misra-cpp23-exempt: MISRA-M23-026 (std-byteswap-unreachable) - case terminates explicitly
    default:
        std::unreachable();
    }
}

} // namespace http
