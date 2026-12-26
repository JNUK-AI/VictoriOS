#include "sse/SSEEncoder.hpp"

#include <cstdlib>
#include <gtest/gtest.h>
#include <iostream>
#include <string_view>

/// @brief Minimal standalone test helpers for `lib/sse` (`REQ-007`, `REQ-010`, `REQ-011`).
/// @details Uses only the C++23 standard library (`ISO/IEC 14882:2024`) with zero third-party
///          testing frameworks.
namespace {

/// @brief Verifies a boolean test condition and aborts with diagnostics on failure.
/// @details Reports the failed condition label to `std::cerr` and stops immediately with
///          `EXIT_FAILURE` so CTest flags the failing assertion (`REQ-003`, `REQ-011`).
/// @param[in] condition Predicate expected to evaluate to `true`.
/// @param[in] label Descriptive assertion label for diagnostic output.
/// @throws None (stops process on failure).
void expect(bool condition, std::string_view label)
{
    EXPECT_TRUE(condition) << label;
}

/// @brief Tests `sse::formatDataFrame` valid output and empty/CR/LF rejections (`REQ-003`, `SSE-001`).
/// @details Verifies `WHATWG HTML §9.2.6` canonical `data: <payload>\n\n` framing and error
///          reporting for empty payloads and embedded `\n` / `\r` characters.
/// @throws None (aborts via `expect` on failure).
void testFormatDataFrame()
{
    const auto ok = sse::formatDataFrame(R"({"id":"c1"})");
    expect(ok.has_value(), "formatDataFrame accepts single-line JSON");
    expect(*ok == "data: {\"id\":\"c1\"}\n\n", "formatDataFrame emits canonical data frame");

    const auto empty = sse::formatDataFrame("");
    expect(
        !empty.has_value() && empty.error() == sse::EncodeError::EmptyPayload, "formatDataFrame rejects empty payload");

    const auto withLf = sse::formatDataFrame("{\"a\":1}\n{\"b\":2}");
    expect(!withLf.has_value() && withLf.error() == sse::EncodeError::ContainsEmbeddedNewline,
        "formatDataFrame rejects embedded LF");

    const auto withCr = sse::formatDataFrame("{\"a\":1}\r{\"b\":2}");
    expect(!withCr.has_value() && withCr.error() == sse::EncodeError::ContainsEmbeddedNewline,
        "formatDataFrame rejects embedded CR");

    expect(!sse::describeError(sse::EncodeError::EmptyPayload).empty(), "describeError EmptyPayload");
    expect(!sse::describeError(sse::EncodeError::ContainsEmbeddedNewline).empty(),
        "describeError ContainsEmbeddedNewline");
    expect(!sse::describeError(sse::EncodeError::InvalidState).empty(), "describeError InvalidState");
}

/// @brief Tests multi-chunk streaming followed by `encodeFinalChunk` and `encodeDone` (`REQ-003`, `SSE-002`).
/// @details Exercises `Open -> Open -> Finalized -> Closed` transitions matching
///          `lib/sse/model/SSEEncoder.tla` and verifies state queries at every step.
/// @throws None (aborts via `expect` on failure).
void testStepwiseStreamLifecycle()
{
    sse::StreamEncoder encoder;
    expect(encoder.state() == sse::StreamState::Open, "initial state is Open");
    expect(encoder.chunkCount() == 0, "initial chunkCount is 0");
    expect(!encoder.doneEmitted(), "initial doneEmitted is false");

    // Open -> encodeDone must fail before final_chunk (DoneOnlyLastInv).
    const auto prematureDone = encoder.encodeDone();
    expect(!prematureDone.has_value() && prematureDone.error() == sse::EncodeError::InvalidState,
        "encodeDone rejected while Open");

    const auto c1 = encoder.encodeChunk(R"({"delta":"hi"})");
    expect(c1.has_value() && *c1 == "data: {\"delta\":\"hi\"}\n\n", "first chunk formatted");
    expect(encoder.chunkCount() == 1, "chunkCount incremented to 1");
    expect(encoder.state() == sse::StreamState::Open, "state remains Open after chunk");

    // Invalid chunk payload must not mutate state or chunkCount.
    const auto badChunk = encoder.encodeChunk("bad\nchunk");
    expect(!badChunk.has_value() && badChunk.error() == sse::EncodeError::ContainsEmbeddedNewline,
        "invalid chunk rejected");
    expect(encoder.chunkCount() == 1, "chunkCount unchanged after rejected chunk");
    expect(encoder.state() == sse::StreamState::Open, "state unchanged after rejected chunk");

    const auto c2 = encoder.encodeChunk(R"({"delta":"!"})");
    expect(c2.has_value() && *c2 == "data: {\"delta\":\"!\"}\n\n", "second chunk formatted");
    expect(encoder.chunkCount() == 2, "chunkCount incremented to 2");

    // Open -> Finalized via encodeFinalChunk.
    const auto fin = encoder.encodeFinalChunk(R"({"finish_reason":"stop"})");
    expect(fin.has_value() && *fin == "data: {\"finish_reason\":\"stop\"}\n\n", "final chunk formatted");
    expect(encoder.state() == sse::StreamState::Finalized, "state is Finalized");
    expect(!encoder.doneEmitted(), "doneEmitted still false while Finalized");

    // Invalid transitions while Finalized (NoChunkAfterFinalInv).
    const auto chunkAfterFinal = encoder.encodeChunk(R"({"delta":"late"})");
    expect(!chunkAfterFinal.has_value() && chunkAfterFinal.error() == sse::EncodeError::InvalidState,
        "encodeChunk rejected while Finalized");
    const auto doubleFinal = encoder.encodeFinalChunk(R"({"finish_reason":"stop"})");
    expect(!doubleFinal.has_value() && doubleFinal.error() == sse::EncodeError::InvalidState,
        "encodeFinalChunk rejected while Finalized");
    const auto atomicAfterFinal = encoder.finishWithFinalChunk(R"({"finish_reason":"stop"})");
    expect(!atomicAfterFinal.has_value() && atomicAfterFinal.error() == sse::EncodeError::InvalidState,
        "finishWithFinalChunk rejected while Finalized");

    // Finalized -> Closed via encodeDone.
    const auto done = encoder.encodeDone();
    expect(done.has_value() && *done == sse::doneFrame, "encodeDone emits canonical [DONE] frame");
    expect(encoder.state() == sse::StreamState::Closed, "state is Closed");
    expect(encoder.doneEmitted(), "doneEmitted is true when Closed");

    // All encoding operations rejected while Closed.
    const auto chunkAfterClose = encoder.encodeChunk(R"({"delta":"x"})");
    expect(!chunkAfterClose.has_value() && chunkAfterClose.error() == sse::EncodeError::InvalidState,
        "encodeChunk rejected while Closed");
    const auto finalAfterClose = encoder.encodeFinalChunk(R"({"finish_reason":"stop"})");
    expect(!finalAfterClose.has_value() && finalAfterClose.error() == sse::EncodeError::InvalidState,
        "encodeFinalChunk rejected while Closed");
    const auto doneAfterClose = encoder.encodeDone();
    expect(!doneAfterClose.has_value() && doneAfterClose.error() == sse::EncodeError::InvalidState,
        "encodeDone rejected while Closed");
    const auto atomicAfterClose = encoder.finishWithFinalChunk(R"({"finish_reason":"stop"})");
    expect(!atomicAfterClose.has_value() && atomicAfterClose.error() == sse::EncodeError::InvalidState,
        "finishWithFinalChunk rejected while Closed");
}

/// @brief Tests atomic `finishWithFinalChunk` for 0-chunk and multi-chunk streams (`REQ-003`, `SSE-002`).
/// @details Confirms invalid payloads do not mutate state and valid payloads transition
///          `Open -> Closed` while emitting both the final chunk and `data: [DONE]\n\n`.
/// @throws None (aborts via `expect` on failure).
void testAtomicFinish()
{
    sse::StreamEncoder zeroChunkEncoder;
    const auto badFinish = zeroChunkEncoder.finishWithFinalChunk("");
    expect(!badFinish.has_value() && badFinish.error() == sse::EncodeError::EmptyPayload,
        "finishWithFinalChunk rejects empty payload");
    expect(
        zeroChunkEncoder.state() == sse::StreamState::Open, "state remains Open after rejected finishWithFinalChunk");
    expect(!zeroChunkEncoder.doneEmitted(), "doneEmitted remains false after rejected finishWithFinalChunk");

    const auto okZero = zeroChunkEncoder.finishWithFinalChunk(R"({"finish_reason":"length"})");
    expect(okZero.has_value() && *okZero == "data: {\"finish_reason\":\"length\"}\n\ndata: [DONE]\n\n",
        "0-chunk finishWithFinalChunk emits final chunk and [DONE]");
    expect(zeroChunkEncoder.state() == sse::StreamState::Closed, "0-chunk stream is Closed");
    expect(zeroChunkEncoder.doneEmitted(), "0-chunk stream doneEmitted is true");
    expect(zeroChunkEncoder.chunkCount() == 0, "0-chunk stream chunkCount is 0");

    sse::StreamEncoder multiChunkEncoder;
    expect(multiChunkEncoder.encodeChunk(R"({"delta":"a"})").has_value(), "multi-chunk delta accepted");
    const auto okMulti = multiChunkEncoder.finishWithFinalChunk(R"({"finish_reason":"stop"})");
    expect(okMulti.has_value() && *okMulti == "data: {\"finish_reason\":\"stop\"}\n\ndata: [DONE]\n\n",
        "multi-chunk finishWithFinalChunk emits final chunk and [DONE]");
    expect(multiChunkEncoder.state() == sse::StreamState::Closed, "multi-chunk stream is Closed");
    expect(multiChunkEncoder.doneEmitted(), "multi-chunk stream doneEmitted is true");
    expect(multiChunkEncoder.chunkCount() == 1, "multi-chunk stream chunkCount is 1");
}

} // namespace

TEST(SSEEncoderTest, FormatDataFrame)
{
    testFormatDataFrame();
}

TEST(SSEEncoderTest, StepwiseStreamLifecycle)
{
    testStepwiseStreamLifecycle();
}

TEST(SSEEncoderTest, AtomicFinish)
{
    testAtomicFinish();
}
