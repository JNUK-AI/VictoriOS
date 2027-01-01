#include <cstdint>
#include <string>
#include <string_view>

/// @brief Grounded prompt assembly and loopback `SSE` client logic for `bosun ask`.
namespace bosun {

namespace {

/// @brief Maximum bytes retained from each prompt slice to bound untrusted input size.
constexpr std::size_t kMaxPromptSliceBytes = 4096U;

/// @brief Copy up to `kMaxPromptSliceBytes`, replacing control bytes and escaping prompt delimiters.
/// @param raw Untrusted input text slice.
/// @return Bounded sanitised text fragment.
/// @satisfies VICTORIOS-BOSUN-001-02
std::string sanitisePromptSlice(std::string_view raw)
{
    const std::size_t limit = (raw.size() > kMaxPromptSliceBytes) ? kMaxPromptSliceBytes : raw.size();
    std::string out;
    out.reserve(limit);
    for (std::size_t i = 0U; i < limit; ++i) {
        const unsigned char b = static_cast<unsigned char>(raw[i]);
        if ((b == '\r') || (b == '\n')) {
            out.push_back(' ');
            continue;
        }
        if (((b < 0x20U) && (b != '\t')) || (b == 0x7FU)) {
            out.push_back('?');
            continue;
        }
        out.push_back(raw[i]);
    }
    std::size_t pos = 0U;
    for (;;) {
        const std::size_t found = out.find("<|im_", pos);
        if (found == std::string::npos) {
            break;
        }
        out[found + 1U] = ' ';
        pos             = found + 5U;
    }
    return out;
}

/// @brief Validate an optional port suffix followed by end-of-string or a slash delimiter.
/// @param[in] rest Substring following the loopback host prefix.
/// @return True when port is absent or strictly within `[1, 65535]` and delimited properly.
/// @satisfies VICTORIOS-BOSUN-001-02
bool hasValidOptionalPortAndPath(std::string_view rest) noexcept
{
    if (rest.empty() || (rest.front() == '/')) {
        return true;
    }
    if (rest.front() != ':') {
        return false;
    }
    rest.remove_prefix(1U);
    std::size_t digits = 0U;
    std::uint32_t port = 0U;
    while ((digits < rest.size()) && (rest[digits] >= '0') && (rest[digits] <= '9')) {
        if (digits >= 5U) {
            return false;
        }
        port = (port * 10U) + static_cast<std::uint32_t>(rest[digits] - '0');
        ++digits;
    }
    if ((digits == 0U) || (port == 0U) || (port > 65535U)) {
        return false;
    }
    return (digits == rest.size()) || (rest[digits] == '/');
}

/// @brief Validate that `endpoint` targets strictly `http://127.0.0.1` with an optional valid port.
/// @param endpoint Candidate URL string.
/// @return True only for exact `127.0.0.1` authority and port in `[1, 65535]`.
/// @satisfies VICTORIOS-BOSUN-001-02
bool isStrictLoopbackEndpoint(std::string_view endpoint) noexcept
{
    constexpr std::string_view kLoopbackPrefix = "http://127.0.0.1";
    if (!endpoint.starts_with(kLoopbackPrefix)) {
        return false;
    }
    return hasValidOptionalPortAndPath(endpoint.substr(kLoopbackPrefix.size()));
}

} // namespace

/// @brief Attach compact `os_spec.json` and read-only `/proc` slices to an operator question.
/// @param question Operator question text.
/// @param osSpecSlice Selected excerpt of `/usr/share/bosun/os_spec.json`.
/// @param procSlice Read-only snapshot of `/proc/{edac,redundancy,security}`.
/// @return Combined grounded prompt string sent exclusively over `127.0.0.1` loopback.
/// @satisfies VICTORIOS-BOSUN-001-02
std::string assembleGroundedPrompt(std::string_view question, std::string_view osSpecSlice, std::string_view procSlice)
{
    return "SPEC:" + sanitisePromptSlice(osSpecSlice) + "\nPROC:" + sanitisePromptSlice(procSlice)
        + "\nQ:" + sanitisePromptSlice(question);
}

/// @brief Extract plain text payload from one `SSE` `data: ...` event frame.
/// @param sseFrame Raw `text/event-stream` line emitted by loopback `herald.elf`.
/// @return Extracted response token fragment, or empty string for non-data lines.
/// @satisfies VICTORIOS-BOSUN-001-02
std::string_view streamLoopbackSse(std::string_view sseFrame) noexcept
{
    constexpr std::string_view kPrefix = "data: ";
    if (!sseFrame.starts_with(kPrefix)) {
        return {};
    }
    std::string_view payload = sseFrame.substr(kPrefix.size());
    while (payload.ends_with('\n') || payload.ends_with('\r')) {
        payload.remove_suffix(1U);
    }
    return payload;
}

/// @brief Execute a deterministic loopback `bosun ask` request framing against `herald.elf`.
/// @param endpoint Target loopback endpoint string (must match strict `http://127.0.0.1[:port][/...]`).
/// @param question Operator natural-language question.
/// @param sseSample Received `SSE` event chunk from loopback server.
/// @return Extracted token answer string, or empty string when endpoint violates loopback policy.
/// @satisfies VICTORIOS-BOSUN-001-02
std::string runBosunAsk(std::string_view endpoint, std::string_view question, std::string_view sseSample)
{
    if (!isStrictLoopbackEndpoint(endpoint) || question.empty()) {
        return {};
    }
    return std::string(streamLoopbackSse(sseSample));
}

} // namespace bosun
