#pragma once

#include <cstdint>
#include <expected>
#include <string>
#include <string_view>

/// @brief Reusable, project-agnostic outbound Server-Sent Events (SSE) encoder library.
/// @details Isolated under `lib/sse/` per `REQ-010` with zero dependencies on Herald headers
///          and zero third-party C/C++ libraries (`REQ-007`, `ISO/IEC 14882:2024`). Formal model
///          and requirements reside in `lib/sse/model/` (`REQ-011`, `SSE-001`..`SSE-004`),
///          scoped strictly to Herald's `REQ-003` streaming contract.
namespace sse {

/// @brief Canonical MIME media type for Server-Sent Events (`WHATWG HTML §9.2`).
/// @details Emitted as the HTTP `Content-Type` header on committed streaming responses
///          (`REQ-003`, `SSE-001`).
inline constexpr std::string_view mediaType { "text/event-stream" };

/// @brief Canonical prefix opening an SSE data field line (`WHATWG HTML §9.2.6`).
/// @details Includes the single trailing space expected by OpenAI SSE streaming clients
///          (`REQ-003`, `SSE-001`).
inline constexpr std::string_view dataPrefix { "data: " };

/// @brief Double LF terminator ending an SSE event block (`WHATWG HTML §9.2.6`).
/// @details Dispatches the buffered event payload to conforming SSE clients (`REQ-003`, `SSE-001`).
inline constexpr std::string_view frameTerminator { "\n\n" };

/// @brief Terminal payload signalling completion of an OpenAI Chat Completions stream.
/// @details Normative sentinel defined by the OpenAI Chat Completions streaming API
///          (`REQ-003`, `SSE-002`).
inline constexpr std::string_view donePayload { "[DONE]" };

/// @brief Fully formatted terminal SSE sentinel frame (`data: [DONE]\n\n`).
/// @details Emitted once immediately after the final chunk frame to close the event stream
///          (`REQ-003`, `SSE-002`, `WHATWG HTML §9.2.6`).
inline constexpr std::string_view doneFrame { "data: [DONE]\n\n" };

/// @brief Classification of outbound SSE frames emitted by `StreamEncoder` (`REQ-003`).
/// @details Mirrors `SSETypes::FrameKind` in `lib/sse/model/SSEModel.sysml` and `FrameKinds`
///          in `lib/sse/model/SSEEncoder.tla` (`REQ-011`, `SSE-001`, `SSE-002`).
/// @satisfies SSE-001-01
enum class FrameKind : std::uint8_t {
    Chunk, ///< Incremental delta event frame (`data: <json>\n\n`).
    FinalChunk, ///< Final chunk frame carrying terminal completion metadata.
    DoneMarker ///< Terminal sentinel frame (`data: [DONE]\n\n`).
};

/// @brief Lifecycle state of an outbound SSE stream (`REQ-003`, `REQ-011`).
/// @details Mirrors `SSETypes::StreamState` in `lib/sse/model/SSEModel.sysml` and `States`
///          in `lib/sse/model/SSEEncoder.tla`. Transitions are strictly monotonic:
///          `Open -> Finalized -> Closed` or atomically `Open -> Closed`.
/// @satisfies SSE-001-01
enum class StreamState : std::uint8_t {
    Open, ///< Accepting incremental chunk frames or finalization.
    Finalized, ///< Final chunk emitted; awaiting terminal `data: [DONE]\n\n` frame.
    Closed ///< Terminal `[DONE]` marker emitted; no further frames permitted.
};

/// @brief Recoverable encoding and state-transition errors returned via `std::expected` (`REQ-007`).
/// @details Enforces `SSE-001` (single-line non-empty payloads) and `SSE-002` (monotonic stream
///          lifecycle) without throwing exceptions (`ISO/IEC 14882:2024`).
/// @satisfies SSE-001-01
enum class EncodeError : std::uint8_t {
    EmptyPayload, ///< Payload is empty and cannot form a valid OpenAI JSON chunk frame.
    ContainsEmbeddedNewline, ///< Payload contains CR (`\r`) or LF (`\n`), violating single-line SSE framing.
    InvalidState ///< Operation is not permitted in the current `StreamState`.
};

/// @brief Formats a single-line payload as a canonical SSE data event frame (`REQ-003`, `SSE-001`).
/// @details Rejects empty payloads and payloads containing embedded CR (`\r`) or LF (`\n`)
///          characters so callers cannot accidentally split an event or inject extra SSE fields
///          (`WHATWG HTML §9.2.6`). Pure C++23 implementation (`REQ-007`, `REQ-010`).
/// @param[in] payload Non-empty, single-line serialised payload string (typically compact JSON).
/// @return Formatted `data: <payload>\n\n` frame on success, or an `EncodeError` on rejection.
/// @throws None (returns error via `std::expected`; propagates `std::bad_alloc` only on OOM).
[[nodiscard]] std::expected<std::string, EncodeError> formatDataFrame(std::string_view payload);

/// @brief Converts an `EncodeError` enumerator to a human-readable diagnostic string (`REQ-003`).
/// @details Uses an exhaustive `switch` with no `default:` label so `-Werror=switch` catches
///          missing enumerators at compile time (`ISO/IEC 14882:2024`).
/// @param[in] error Error value to describe.
/// @return Static string view naming the failure reason.
/// @throws None (noexcept).
[[nodiscard]] std::string_view describeError(EncodeError error) noexcept;

/// @brief Stateful outbound SSE stream encoder enforcing `lib/sse/model/SSEEncoder.tla` (`REQ-003`, `REQ-011`).
/// @details Implements the monotonic lifecycle `Open -> Finalized -> Closed` (or atomic
///          `Open -> Closed` via `finishWithFinalChunk`). In accordance with `RFC 9112 §6` and
///          `SSE-003` (`NoErrorAfterSSECommitInv`), this type intentionally exposes **no**
///          HTTP error-status reset API once created for a committed `text/event-stream` response.
/// @satisfies SSE-001-01
class StreamEncoder {
public:
    /// @brief Returns the current lifecycle state of the SSE stream (`SSE-002`).
    /// @details Reflects the `state` variable in `lib/sse/model/SSEEncoder.tla`.
    /// @return Current `StreamState` (`Open`, `Finalized`, or `Closed`).
    /// @throws None (noexcept).
    [[nodiscard]] StreamState state() const noexcept
    {
        return m_state;
    }

    /// @brief Returns the number of incremental chunk frames successfully emitted (`SSE-001`).
    /// @details Excludes the final chunk and the terminal `data: [DONE]\n\n` marker.
    /// @return Count of emitted `FrameKind::Chunk` frames.
    /// @throws None (noexcept).
    [[nodiscard]] std::uint64_t chunkCount() const noexcept
    {
        return m_chunkCount;
    }

    /// @brief Reports whether the terminal `data: [DONE]\n\n` frame was emitted (`SSE-002`).
    /// @details Mirrors `done_emitted` in `lib/sse/model/SSEEncoder.tla`; invariant:
    ///          `doneEmitted() == (state() == StreamState::Closed)`.
    /// @return `true` when `data: [DONE]\n\n` was emitted, otherwise `false`.
    /// @throws None (noexcept).
    [[nodiscard]] bool doneEmitted() const noexcept
    {
        return m_doneEmitted;
    }

    /// @brief Encodes an incremental chunk frame while the stream is `Open` (`REQ-003`, `SSE-001`).
    /// @details Corresponds to `EmitChunk` in `lib/sse/model/SSEEncoder.tla`. Leaves stream state
    ///          in `Open` and increments `chunkCount()` only when payload validation succeeds.
    /// @param[in] jsonPayload Non-empty single-line JSON chunk payload.
    /// @return Formatted `data: <jsonPayload>\n\n` frame, or `EncodeError` without mutating state.
    /// @throws std::bad_alloc when constructing the output string fails.
    [[nodiscard]] std::expected<std::string, EncodeError> encodeChunk(std::string_view jsonPayload);

    /// @brief Encodes the final chunk frame and transitions `Open -> Finalized` (`REQ-003`, `SSE-002`).
    /// @details Corresponds to `EmitFinalChunk` in `lib/sse/model/SSEEncoder.tla`. Validates
    ///          `jsonPayload` before transitioning state so failed calls leave the stream `Open`.
    /// @param[in] jsonPayload Non-empty single-line JSON final chunk payload.
    /// @return Formatted `data: <jsonPayload>\n\n` frame, or `EncodeError` without mutating state.
    /// @throws std::bad_alloc when constructing the output string fails.
    [[nodiscard]] std::expected<std::string, EncodeError> encodeFinalChunk(std::string_view jsonPayload);

    /// @brief Emits the terminal `data: [DONE]\n\n` sentinel and transitions `Finalized -> Closed` (`REQ-003`,
    /// `SSE-002`).
    /// @details Corresponds to `EmitDone` in `lib/sse/model/SSEEncoder.tla`. Enforces
    ///          `DoneOnlyLastInv` and `ClosedImpliesDoneInv` by rejecting calls outside `Finalized`.
    /// @return `doneFrame` (`"data: [DONE]\n\n"`) on success, or `EncodeError::InvalidState`.
    /// @throws None (noexcept).
    [[nodiscard]] std::expected<std::string_view, EncodeError> encodeDone() noexcept;

    /// @brief Atomically emits the final chunk and terminal `[DONE]` marker (`Open -> Closed`) (`REQ-003`, `SSE-002`).
    /// @details Corresponds to `FinishAtomic` in `lib/sse/model/SSEEncoder.tla`. Validates
    ///          `jsonPayload` before mutating state so invalid payloads leave the stream `Open`.
    /// @param[in] jsonPayload Non-empty single-line JSON final chunk payload.
    /// @return Concatenated `data: <jsonPayload>\n\ndata: [DONE]\n\n`, or `EncodeError`.
    /// @throws std::bad_alloc when constructing the output string fails.
    [[nodiscard]] std::expected<std::string, EncodeError> finishWithFinalChunk(std::string_view jsonPayload);

private:
    StreamState m_state { StreamState::Open }; ///< Monotonic stream lifecycle state (`SSE-002`, `SSE-003`).
    std::uint64_t m_chunkCount { 0 }; ///< Number of incremental chunk frames emitted (`SSE-001`).
    bool m_doneEmitted { false }; ///< `true` iff `data: [DONE]\n\n` has been emitted (`SSE-002`).
};

} // namespace sse
