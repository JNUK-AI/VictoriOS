// REQ-001, REQ-003, REQ-004, REQ-007, REQ-010, REQ-011.
#include "../../src/Parser.cpp"
#include "../../src/ResponseWriter.cpp"
#include "../../src/Types.cpp"

#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <string_view>

/// @brief Bounded `libFuzzer` entry point for `lib/http` framing, parsing, Bearer extraction, and commit safety.
/// @details Asserts strict cross-consistency between `http::inspectRequestFraming` and `http::parseRequest`
///          across arbitrary byte sequences under `ASan`/`UBSan`, and verifies `NoErrorAfterSSECommitInv`
///          (`REQ-001`, `REQ-003`, `REQ-004`, `RFC 9112 §6`, `HttpResponseCommit.tla`).
/// @param[in] data Pointer to fuzzer-supplied byte buffer.
/// @param[in] size Number of bytes in `data`.
/// @return Always `0` per the `libFuzzer` contract.
/// @throws None (aborts on invariant violation).
extern "C" int LLVMFuzzerTestOneInput(const std::uint8_t* data, std::size_t size)
{
    constexpr std::size_t fuzzMaxHeaders = 512;
    constexpr std::size_t fuzzMaxBody    = 1024;
    const std::string_view input(reinterpret_cast<const char*>(data), size);

    const http::RequestFraming framing = http::inspectRequestFraming(input, fuzzMaxHeaders, fuzzMaxBody);
    const auto parsed                  = http::parseRequest(input, fuzzMaxHeaders, fuzzMaxBody);

    // Exhaustive switch without default: (-Werror=switch enforces coverage, ISO/IEC 14882:2024).
    switch (framing.status) {
    case http::FramingStatus::Complete:
        if (!parsed.has_value() || framing.expectedTotalBytes > input.size())
            std::abort();
        break;
    case http::FramingStatus::Invalid:
        if (parsed.has_value() || !framing.error.has_value() || parsed.error() != *framing.error)
            std::abort();
        break;
    case http::FramingStatus::NeedMoreHeaders:
    case http::FramingStatus::NeedMoreBody:
        if (parsed.has_value() || parsed.error() != http::ParseErrorCode::Incomplete)
            std::abort();
        break;
    }

    if (parsed.has_value()) {
        if (parsed->version != "HTTP/1.1" || parsed->body.size() > fuzzMaxBody)
            std::abort();
        if (const auto token = http::extractBearerToken(*parsed); token.has_value() && token->empty())
            std::abort();
    }

    http::ResponseWriter writer;
    if (!writer.commitEventStreamHeaders().has_value())
        std::abort();
    if (writer.writeResponse(http::StatusCode::InternalServerError, "application/json", "{}").error()
        != http::WriteErrorCode::AlreadyCommitted) {
        std::abort();
    }
    if (!writer.closeStream().has_value())
        std::abort();

    return 0;
}
