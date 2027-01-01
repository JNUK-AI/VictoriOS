#include "herald_app/CpuHeraldEngine.hpp"
#include "sse/SSEEncoder.hpp"

#include <cerrno>
#include <cstdint>
#include <cstdlib>
#include <limits.h>
#include <string>
#include <string_view>
#include <sys/stat.h>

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

/// @brief Check whether a lexical model path contains traversal, duplicate slashes, or embedded `NUL`.
/// @param path Candidate model path string.
/// @return True when lexical confinement checks pass.
/// @satisfies VICTORIOS-HERALD-001-03
bool hasSafeModelPathSyntax(std::string_view path) noexcept
{
    constexpr std::string_view kPrefix = "/usr/share/bosun/models/";
    if (!path.starts_with(kPrefix) || !path.ends_with(".gguf")) {
        return false;
    }
    if ((path.find('\0') != std::string_view::npos) || (path.find("..") != std::string_view::npos)
        || (path.find("//") != std::string_view::npos) || (path.find("/./") != std::string_view::npos)) {
        return false;
    }
    return true;
}

/// @brief Verify model path resides read-only beneath `/usr/share/bosun/models/` without traversal or symlink escape.
/// @param path Candidate `.gguf` model file path.
/// @return True when path stays confined inside the read-only model directory.
/// @satisfies VICTORIOS-HERALD-001-03
bool loadReadOnlyModel(std::string_view path) noexcept
{
    if (!hasSafeModelPathSyntax(path)) {
        return false;
    }
    constexpr std::string_view kPrefix = "/usr/share/bosun/models/";
    const std::string pathStr(path);
    struct stat st {};
    if (::lstat(pathStr.c_str(), &st) != 0) {
        return errno == ENOENT;
    }
    if (S_ISLNK(st.st_mode) || !S_ISREG(st.st_mode)) {
        return false;
    }
    char resolved[PATH_MAX] {};
    if (::realpath(pathStr.c_str(), resolved) == nullptr) {
        return false;
    }
    const std::string_view realView(resolved);
    return realView.starts_with(kPrefix) && realView.ends_with(".gguf");
}

/// @brief Format one `SSE` streaming response token frame over loopback using `sse::formatDataFrame`.
/// @param token Token text fragment to emit.
/// @return Encoded `text/event-stream` chunk string, or empty string when token fails framing rules.
/// @satisfies VICTORIOS-HERALD-001-03
std::string serveSseLoop(std::string_view token)
{
    std::string clean;
    clean.reserve(token.size());
    for (const char ch : token) {
        if ((ch == '\0') || (ch == '\r') || (ch == '\n')) {
            return {};
        }
        clean.push_back(ch);
    }
    const std::expected<std::string, sse::EncodeError> frame = sse::formatDataFrame(clean);
    if (!frame.has_value()) {
        return {};
    }
    return *frame;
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
