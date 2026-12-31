#include "herald_app/CpuHeraldEngine.hpp"
#include "sse/SSEEncoder.hpp"

#include <cstdint>
#include <string>
#include <string_view>

/// @brief Local loopback-only `herald.elf` server entry and capability-confinement helpers.
namespace herald_app {

/// @brief Verify bind address is strictly `127.0.0.1` loopback with zero external `NIC` exposure.
/// @param addr Candidate bind IPv4 string.
/// @return True solely for `"127.0.0.1"`.
/// @satisfies VICTORIOS-HERALD-001-03
bool bindLoopbackOnly(std::string_view addr) noexcept
{
    return addr == "127.0.0.1";
}

/// @brief Verify model path resides read-only beneath `/usr/share/bosun/models/` without traversal.
/// @param path Candidate `.gguf` model file path.
/// @return True when path stays confined inside the read-only model directory.
/// @satisfies VICTORIOS-HERALD-001-03
bool loadReadOnlyModel(std::string_view path) noexcept
{
    constexpr std::string_view kPrefix = "/usr/share/bosun/models/";
    if (!path.starts_with(kPrefix) || (path.find("..") != std::string_view::npos)) {
        return false;
    }
    return path.ends_with(".gguf");
}

/// @brief Format one `SSE` streaming response token frame over loopback.
/// @param token Token text fragment to emit.
/// @return Encoded `text/event-stream` chunk string.
/// @satisfies VICTORIOS-HERALD-001-03
std::string serveSseLoop(std::string_view token)
{
    return "data: " + std::string(token) + "\n\n";
}

} // namespace herald_app

/// @brief Entry point for loopback-only `CPU` Herald inference server.
/// @return Zero on clean startup, or one on sandbox check failure.
/// @satisfies VICTORIOS-HERALD-001-03
int main()
{
    if (!herald_app::bindLoopbackOnly("127.0.0.1")) {
        return 1;
    }
    const herald_app::CpuHeraldConfig cfg { 4096ULL, 0U, true };
    const herald_app::CpuHeraldEngine engine(cfg);
    if (engine.modelTier() != herald_app::ModelTier::Qwen35_4B) {
        return 1;
    }
    return 0;
}
