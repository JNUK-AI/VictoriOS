#pragma once

#include "http/Types.hpp"

#include <cstdint>
#include <expected>
#include <optional>
#include <span>
#include <string>
#include <string_view>

namespace http {

/// @brief Lifecycle states of `ResponseWriter` (`REQ-003`, `HTTP-003`).
/// @details Mirrors `HttpTypes::ResponseWriterState` in `lib/http/model/HttpModel.sysml` and
///          `WriterStates` in `lib/http/model/HttpResponseCommit.tla`.
/// @satisfies HTTP-003-01
enum class WriterState : std::uint8_t {
    Open, ///< No response headers have been emitted yet.
    Committed, ///< HTTP `200 text/event-stream` headers are committed; only stream body writes allowed.
    Closed ///< Response is complete and no further writes are permitted.
};

/// @brief Recoverable `ResponseWriter` error codes (`REQ-003`, `REQ-004`, `HTTP-003`).
/// @details Enforces the irreversible header commitment boundary of `RFC 9112 §6`.
/// @satisfies HTTP-003-01
enum class WriteErrorCode : std::uint8_t {
    AlreadyCommitted, ///< Headers have already been committed; status cannot be overridden
                      ///< (`NoErrorAfterSSECommitInv`).
    NotCommitted, ///< Stream body write or close requested before headers were committed.
    AlreadyClosed, ///< Response has already been closed.
    InvalidHeaderValue ///< Header value contains CR or LF characters.
};

/// @brief Formats HTTP/1.1 responses while enforcing irreversible header commitment (`REQ-003`, `HTTP-003`).
/// @details Implements the state machine proved in `lib/http/model/HttpResponseCommit.tla`:
///          `Open -> Closed` via `writeResponse`, or `Open -> Committed -> Closed` via
///          `commitEventStreamHeaders`, zero or more `writeStreamChunk` calls, and `closeStream`.
/// @satisfies HTTP-003-01
class ResponseWriter {
public:
    /// @brief Returns the current writer lifecycle state.
    /// @details Reflects `writer_state` in `lib/http/model/HttpResponseCommit.tla`.
    /// @return Current `WriterState`.
    /// @throws None (noexcept).
    [[nodiscard]] WriterState state() const noexcept
    {
        return m_state;
    }

    /// @brief Reports whether HTTP response headers are committed (`RFC 9112 §6`).
    /// @details Mirrors `headers_committed` in `lib/http/model/HttpResponseCommit.tla`.
    /// @return `true` once headers are committed, otherwise `false`.
    /// @throws None (noexcept).
    [[nodiscard]] bool headersCommitted() const noexcept
    {
        return m_headersCommitted;
    }

    /// @brief Returns the committed HTTP status code, when headers are committed.
    /// @details Guaranteed to be `StatusCode::Ok` whenever a streaming response is active
    ///          (`StreamAlways200Inv`).
    /// @return Committed `StatusCode`, or `std::nullopt` while `Open`.
    /// @throws None (noexcept).
    [[nodiscard]] std::optional<StatusCode> committedStatus() const noexcept
    {
        return m_committedStatus;
    }

    /// @brief Formats a complete non-streaming HTTP/1.1 response and transitions `Open -> Closed`.
    /// @details Rejects calls when `Committed` (`AlreadyCommitted`) or `Closed` (`AlreadyClosed`)
    ///          so committed SSE streams can never revert to HTTP 500 (`RFC 9112 §6`).
    /// @param[in] status HTTP response status code.
    /// @param[in] contentType `Content-Type` header value (must not contain CR or LF; omitted when empty on `204`).
    /// @param[in] body Complete response body bytes (omitted on `204 No Content`).
    /// @param[in] extraHeaders Optional validated response headers (for example, CORS headers).
    /// @param[in] keepAlive Emits `Connection: keep-alive` when `true`, else `Connection: close`.
    /// @return Serialised HTTP/1.1 response message, or `WriteErrorCode`.
    /// @throws std::bad_alloc when building the output string fails.
    [[nodiscard]] std::expected<std::string, WriteErrorCode> writeResponse(StatusCode status,
        std::string_view contentType, std::string_view body, std::span<const Header> extraHeaders = {},
        bool keepAlive = false);

    /// @brief Commits HTTP `200 text/event-stream` headers and transitions `Open -> Committed`.
    /// @details Corresponds to `CommitStreamHeaders` in `lib/http/model/HttpResponseCommit.tla`.
    /// @param[in] extraHeaders Optional validated response headers (for example, CORS headers).
    /// @return Serialised HTTP/1.1 response header block terminated by `\r\n\r\n`, or `WriteErrorCode`.
    /// @throws std::bad_alloc when building the header string fails.
    [[nodiscard]] std::expected<std::string, WriteErrorCode> commitEventStreamHeaders(
        std::span<const Header> extraHeaders = {});

    /// @brief Validates and passes through a streaming body chunk while `Committed`.
    /// @details Corresponds to `WriteStreamBody` in `lib/http/model/HttpResponseCommit.tla`.
    /// @param[in] chunk Pre-encoded stream chunk bytes (for example, from `SSE::StreamEncoder`).
    /// @return `chunk` view when `Committed`, or `WriteErrorCode`.
    /// @throws None (noexcept).
    [[nodiscard]] std::expected<std::string_view, WriteErrorCode> writeStreamChunk(
        std::string_view chunk) const noexcept;

    /// @brief Closes an active committed stream and transitions `Committed -> Closed`.
    /// @details Corresponds to `CloseStream` in `lib/http/model/HttpResponseCommit.tla`.
    /// @return Empty expected on success, or `WriteErrorCode` when not `Committed`.
    /// @throws None (noexcept).
    [[nodiscard]] std::expected<void, WriteErrorCode> closeStream() noexcept;

private:
    WriterState m_state { WriterState::Open }; ///< Current monotonic writer state (`HTTP-003`).
    bool m_headersCommitted { false }; ///< `true` once headers are irreversibly committed.
    std::optional<StatusCode> m_committedStatus {}; ///< Status code locked at header commit time.
};

/// @brief Converts a `WriteErrorCode` enumerator to a human-readable diagnostic string.
/// @details Exhaustive `switch` with unreachable `default:` guard (`-Werror=switch`, `ISO/IEC 14882:2024`).
/// @param[in] code Write error code.
/// @return Static string view describing the failure.
/// @throws None (noexcept).
[[nodiscard]] std::string_view describeWriteError(WriteErrorCode code) noexcept;

} // namespace http
