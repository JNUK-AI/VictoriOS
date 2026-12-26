#include "sse/SSEEncoder.hpp"

#include <utility>

namespace sse {

/// @satisfies SSE-001-02
std::expected<std::string, EncodeError> formatDataFrame(std::string_view payload)
{
    // REQ-003 / SSE-001: reject empty payloads so emitted events always carry a JSON body.
    if (payload.empty())
        return std::unexpected(EncodeError::EmptyPayload);

    // WHATWG HTML §9.2.6 / SSE-001: embedded CR or LF would split the 'data:' field line
    // or prematurely terminate the SSE event block.
    if (payload.find_first_of("\r\n") != std::string_view::npos)
        return std::unexpected(EncodeError::ContainsEmbeddedNewline);

    std::string frame;
    frame.reserve(dataPrefix.size() + payload.size() + frameTerminator.size());
    frame.append(dataPrefix);
    frame.append(payload);
    frame.append(frameTerminator);
    return frame;
}

/// @satisfies SSE-001-02
std::string_view describeError(EncodeError error) noexcept
{
    // Exhaustive switch without default: (-Werror=switch enforces coverage, ISO/IEC 14882:2024).
    switch (error) {
    case EncodeError::EmptyPayload:
        return "SSE payload must not be empty";
    case EncodeError::ContainsEmbeddedNewline:
        return "SSE payload must not contain embedded CR or LF characters";
    case EncodeError::InvalidState:
        return "SSE operation is invalid for the current stream state";
    default:
        break;
    }
    std::unreachable();
}

std::expected<std::string, EncodeError> StreamEncoder::encodeChunk(std::string_view jsonPayload)
{
    // SSEEncoder.tla (EmitChunk) / NoChunkAfterFinalInv: incremental chunks are valid only while Open.
    if (m_state != StreamState::Open)
        return std::unexpected(EncodeError::InvalidState);

    std::expected<std::string, EncodeError> frame = formatDataFrame(jsonPayload);
    if (!frame)
        return std::unexpected(frame.error());

    ++m_chunkCount;
    return frame;
}

std::expected<std::string, EncodeError> StreamEncoder::encodeFinalChunk(std::string_view jsonPayload)
{
    // SSEEncoder.tla (EmitFinalChunk): validate payload before advancing Open -> Finalized.
    if (m_state != StreamState::Open)
        return std::unexpected(EncodeError::InvalidState);

    std::expected<std::string, EncodeError> frame = formatDataFrame(jsonPayload);
    if (!frame)
        return std::unexpected(frame.error());

    m_state = StreamState::Finalized;
    return frame;
}

std::expected<std::string_view, EncodeError> StreamEncoder::encodeDone() noexcept
{
    // SSEEncoder.tla (EmitDone) / DoneOnlyLastInv / ClosedImpliesDoneInv:
    // [DONE] may only immediately follow final_chunk while Finalized.
    if (m_state != StreamState::Finalized)
        return std::unexpected(EncodeError::InvalidState);

    m_state       = StreamState::Closed;
    m_doneEmitted = true;
    return doneFrame;
}

std::expected<std::string, EncodeError> StreamEncoder::finishWithFinalChunk(std::string_view jsonPayload)
{
    // SSEEncoder.tla (FinishAtomic) / REQ-003 / SSE-002: validate payload before mutating state
    // so callers retain an Open stream on invalid input.
    if (m_state != StreamState::Open)
        return std::unexpected(EncodeError::InvalidState);

    std::expected<std::string, EncodeError> frame = formatDataFrame(jsonPayload);
    if (!frame)
        return std::unexpected(frame.error());

    frame->append(doneFrame);
    m_state       = StreamState::Closed;
    m_doneEmitted = true;
    return frame;
}

} // namespace sse
