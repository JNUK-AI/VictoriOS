// REQ-003, REQ-007, REQ-010, REQ-011.
#include "../../src/SSEEncoder.cpp"

#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <string_view>

/// @brief Bounded `libFuzzer` entry point for `sse::formatDataFrame` and `sse::StreamEncoder`.
/// @details Exercises arbitrary byte inputs under `ASan`/`UBSan` to confirm empty/CR/LF
///          rejection, canonical `data: ...\n\n` framing, and post-`[DONE]` state closure
///          (`REQ-003`, `WHATWG HTML §9.2`, `SSEEncoder.tla`).
/// @param[in] data Pointer to fuzzer-supplied byte buffer.
/// @param[in] size Number of bytes in `data`.
/// @return Always `0` per the `libFuzzer` contract.
/// @throws None (aborts on invariant violation).
extern "C" int LLVMFuzzerTestOneInput(const std::uint8_t* data, std::size_t size)
{
    const std::string_view input(reinterpret_cast<const char*>(data), size);

    if (const auto frame = sse::formatDataFrame(input); frame.has_value()) {
        if (!frame->starts_with("data: ") || !frame->ends_with("\n\n"))
            std::abort();
        if (input.empty() || input.find('\n') != std::string_view::npos || input.find('\r') != std::string_view::npos)
            std::abort();
    }

    sse::StreamEncoder encoder;
    if (size >= 1) {
        const auto chunk = encoder.encodeChunk(input);
        if (chunk.has_value() && (!chunk->starts_with("data: ") || !chunk->ends_with("\n\n")))
            std::abort();
    }

    const auto finalChunk = encoder.encodeFinalChunk(input.empty() ? std::string_view { "{}" } : input);
    if (finalChunk.has_value()) {
        const auto done = encoder.encodeDone();
        if (!done.has_value() || *done != "data: [DONE]\n\n")
            std::abort();
        if (encoder.encodeChunk("{}").has_value())
            std::abort();
    }

    return 0;
}
