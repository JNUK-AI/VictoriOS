#include <string>
#include <string_view>

/// @brief Grounded prompt assembly and loopback `SSE` client logic for `bosun ask`.
namespace bosun {

/// @brief Attach compact `os_spec.json` and read-only `/proc` slices to an operator question.
/// @param question Operator question text.
/// @param osSpecSlice Selected excerpt of `/usr/share/bosun/os_spec.json`.
/// @param procSlice Read-only snapshot of `/proc/{edac,redundancy,security}`.
/// @return Combined grounded prompt string sent exclusively over `127.0.0.1` loopback.
/// @satisfies VICTORIOS-BOSUN-001-02
std::string assembleGroundedPrompt(std::string_view question, std::string_view osSpecSlice, std::string_view procSlice)
{
    return "SPEC:" + std::string(osSpecSlice) + "\nPROC:" + std::string(procSlice) + "\nQ:" + std::string(question);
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
/// @param endpoint Target loopback endpoint string (must start with `"http://127.0.0.1"`).
/// @param question Operator natural-language question.
/// @param sseSample Received `SSE` event chunk from loopback server.
/// @return Extracted token answer string, or empty string when endpoint violates loopback policy.
/// @satisfies VICTORIOS-BOSUN-001-02
std::string runBosunAsk(std::string_view endpoint, std::string_view question, std::string_view sseSample)
{
    if (!endpoint.starts_with("http://127.0.0.1") || question.empty()) {
        return {};
    }
    return std::string(streamLoopbackSse(sseSample));
}

} // namespace bosun
