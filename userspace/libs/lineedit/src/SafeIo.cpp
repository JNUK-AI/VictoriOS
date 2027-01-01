#include "lineedit/SafeIo.hpp"

#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>

#include <array>
#include <atomic>
#include <cerrno>
#include <cstdint>
#include <filesystem>

namespace lineedit {

namespace {

/// @brief Allocate the next monotonic suffix counter for unique sibling temporary file names.
/// @return Monotonically increasing sequence identifier.
/// @satisfies VICTORIOS-LINEEDIT-025
[[nodiscard]] std::uint64_t nextTempSeq() noexcept
{
    static std::atomic<std::uint64_t> counter { 0U };
    return counter.fetch_add(1U, std::memory_order_relaxed);
}

/// @brief Minimal RAII wrapper closing a POSIX file descriptor deterministically.
/// @satisfies VICTORIOS-LINEEDIT-025
class ScopedFd final {
public:
    /// @brief Take ownership of `fd`.
    /// @param[in] fd Open descriptor or `-1`.
    explicit ScopedFd(int fd) noexcept
        : m_fd(fd)
    {
    }

    /// @brief Close the owned descriptor when valid.
    ~ScopedFd() noexcept
    {
        reset();
    }

    /// @brief Disallow copy construction.
    ScopedFd(const ScopedFd&) = delete;
    /// @brief Disallow copy assignment.
    ScopedFd& operator=(const ScopedFd&) = delete;
    /// @brief Disallow move construction.
    ScopedFd(ScopedFd&&) = delete;
    /// @brief Disallow move assignment.
    ScopedFd& operator=(ScopedFd&&) = delete;

    /// @brief Return the underlying descriptor integer.
    /// @return Owned descriptor or `-1`.
    [[nodiscard]] int get() const noexcept
    {
        return m_fd;
    }

    /// @brief Close the current descriptor and adopt `nextFd`.
    /// @param[in] nextFd Replacement descriptor or `-1`.
    void reset(int nextFd = -1) noexcept
    {
        if (m_fd >= 0) {
            const int rc { ::close(m_fd) };
            if (rc != 0) {
                m_fd = nextFd;
                return;
            }
        }
        m_fd = nextFd;
    }

private:
    /// @brief Owned file descriptor.
    int m_fd { -1 };
};

/// @brief Open a regular file and return an owning descriptor without closing it.
/// @param[in] pathStr Filesystem path string.
/// @param[in] maxBytes Maximum permitted byte count.
/// @param[out] outErrno Receives `errno` on open failure.
/// @return Valid descriptor integer or error message.
/// @satisfies VICTORIOS-LINEEDIT-025
[[nodiscard]] std::expected<int, std::string> acquireRegularFd(
    const std::string& pathStr, std::size_t maxBytes, int& outErrno)
{
    outErrno = 0;
    const int flags { static_cast<int>(static_cast<unsigned int>(O_RDONLY) | static_cast<unsigned int>(O_NONBLOCK)
        | static_cast<unsigned int>(O_NOFOLLOW) | static_cast<unsigned int>(O_CLOEXEC)) };
    const int rawFd { ::open(pathStr.c_str(), flags) };
    if (rawFd < 0) {
        outErrno = errno;
        return std::unexpected("failed to open file: " + pathStr);
    }
    struct stat st {};
    if (::fstat(rawFd, &st) != 0) {
        const int closeRc { ::close(rawFd) };
        if (closeRc != 0) {
            return std::unexpected("failed to stat file: " + pathStr);
        }
        return std::unexpected("failed to stat file: " + pathStr);
    }
    if (!S_ISREG(st.st_mode)) {
        const int closeRc { ::close(rawFd) };
        if (closeRc != 0) {
            return std::unexpected("refusing non-regular file: " + pathStr);
        }
        return std::unexpected("refusing non-regular file: " + pathStr);
    }
    if ((st.st_size < 0) || (static_cast<std::size_t>(st.st_size) > maxBytes)) {
        const int closeRc { ::close(rawFd) };
        if (closeRc != 0) {
            return std::unexpected("file size exceeds maximum bound: " + pathStr);
        }
        return std::unexpected("file size exceeds maximum bound: " + pathStr);
    }
    return rawFd;
}

/// @brief Read all bytes from an already-validated regular file descriptor up to `maxBytes`.
/// @param[in] fd Owned regular file descriptor.
/// @param[in] maxBytes Maximum byte count allowed during reading.
/// @param[in] pathStr Path string for diagnostics.
/// @return File contents or error string.
/// @satisfies VICTORIOS-LINEEDIT-025
[[nodiscard]] std::expected<std::string, std::string> readFdBounded(
    int fd, std::size_t maxBytes, const std::string& pathStr)
{
    std::string out;
    std::array<char, 4096U> buf {};
    for (;;) {
        const ssize_t n { ::read(fd, buf.data(), buf.size()) };
        if (n == 0) {
            return out;
        }
        if (n < 0) {
            if (errno == EINTR) {
                continue;
            }
            return std::unexpected("failed to read file: " + pathStr);
        }
        const std::size_t got { static_cast<std::size_t>(n) };
        if ((out.size() > maxBytes) || (got > (maxBytes - out.size()))) {
            return std::unexpected("file grew beyond maximum bound: " + pathStr);
        }
        out.append(buf.data(), got);
    }
}

/// @brief Write all bytes of `content` retrying interrupted system calls.
/// @param[in] fd Open writable file descriptor.
/// @param[in] content Byte view to persist.
/// @return True when all bytes were written cleanly.
/// @satisfies VICTORIOS-LINEEDIT-025
[[nodiscard]] bool writeAllRetrying(int fd, std::string_view content) noexcept
{
    std::size_t written { 0U };
    while (written < content.size()) {
        const ssize_t n { ::write(fd, content.data() + written, content.size() - written) };
        if (n < 0) {
            if (errno == EINTR) {
                continue;
            }
            return false;
        }
        if (n == 0) {
            return false;
        }
        written += static_cast<std::size_t>(n);
    }
    return true;
}

/// @brief Create parent directories when absent and restrict newly created directory mode to `0700`.
/// @param[in] parent Parent directory path.
/// @satisfies VICTORIOS-LINEEDIT-025
void ensurePrivateParentDir(const std::filesystem::path& parent)
{
    if (parent.empty()) {
        return;
    }
    std::error_code existsEc;
    const bool existed { std::filesystem::exists(parent, existsEc) };
    std::error_code createEc;
    std::filesystem::create_directories(parent, createEc);
    if ((!existed) && (!createEc)) {
        const std::string parentStr { parent.string() };
        const int rc { ::chmod(parentStr.c_str(), 0x1C0) };
        if (rc != 0) {
            // Keep created directory even if host filesystem ignores POSIX mode bits.
        }
    }
}

/// @brief Open a unique sibling temporary file with mode `0600` (`O_EXCL | O_CLOEXEC`).
/// @param[in] pathStr Final target path.
/// @param[out] outTmpPath Receives the created temporary path.
/// @return Valid descriptor integer or error string.
/// @satisfies VICTORIOS-LINEEDIT-025
[[nodiscard]] std::expected<int, std::string> openPrivateTempFile(const std::string& pathStr, std::string& outTmpPath)
{
    const unsigned int flags { static_cast<unsigned int>(O_WRONLY) | static_cast<unsigned int>(O_CREAT)
        | static_cast<unsigned int>(O_EXCL) | static_cast<unsigned int>(O_CLOEXEC) };
    const pid_t pid { ::getpid() };
    for (std::size_t attempt { 0U }; attempt < 16U; ++attempt) {
        const std::uint64_t seq { nextTempSeq() };
        outTmpPath = pathStr + ".tmp." + std::to_string(pid) + "." + std::to_string(seq);
        const int fd { ::open(outTmpPath.c_str(), static_cast<int>(flags), 0x180) };
        if (fd >= 0) {
            return fd;
        }
        if (errno != EEXIST) {
            return std::unexpected("failed to create temporary file: " + pathStr);
        }
    }
    return std::unexpected("exhausted temporary file attempts: " + pathStr);
}

/// @brief Remove a temporary file best-effort after an atomic write error.
/// @param[in] tmpPath Temporary file path to unlink.
/// @satisfies VICTORIOS-LINEEDIT-025
void unlinkTempQuietly(const std::string& tmpPath) noexcept
{
    const int rc { ::unlink(tmpPath.c_str()) };
    if (rc != 0) {
        // Ignore cleanup errors when returning the primary failure.
    }
}

/// @brief Return whether bytes at `offset` encode a two-byte `UTF-8` `C1` control (`U+0080..U+009F`).
/// @param[in] text Input byte view.
/// @param[in] offset Current byte index.
/// @return True when `text[offset..offset+1]` is a `C1` control code.
/// @satisfies VICTORIOS-LINEEDIT-025
[[nodiscard]] bool isUtf8C1Control(std::string_view text, std::size_t offset) noexcept
{
    if ((offset + 1U) >= text.size()) {
        return false;
    }
    const std::uint8_t lead { static_cast<std::uint8_t>(text[offset]) };
    const std::uint8_t tail { static_cast<std::uint8_t>(text[offset + 1U]) };
    return (lead == 0xC2U) && (tail >= 0x80U) && (tail <= 0x9FU);
}

} // namespace

/// @satisfies VICTORIOS-LINEEDIT-024
std::expected<std::string, std::string> readRegularFileBounded(std::string_view path, std::size_t maxBytes)
{
    const std::string pathStr { path };
    int openErr { 0 };
    const std::expected<int, std::string> fdRes { acquireRegularFd(pathStr, maxBytes, openErr) };
    if (!fdRes.has_value()) {
        return std::unexpected(fdRes.error());
    }
    ScopedFd fd(*fdRes);
    return readFdBounded(fd.get(), maxBytes, pathStr);
}

/// @satisfies VICTORIOS-LINEEDIT-024
std::expected<std::optional<std::string>, std::string> readOptionalRegularFileBounded(
    std::string_view path, std::size_t maxBytes)
{
    const std::string pathStr { path };
    int openErr { 0 };
    const std::expected<int, std::string> fdRes { acquireRegularFd(pathStr, maxBytes, openErr) };
    if (!fdRes.has_value()) {
        if (openErr == ENOENT) {
            return std::optional<std::string> {};
        }
        return std::unexpected(fdRes.error());
    }
    ScopedFd fd(*fdRes);
    const std::expected<std::string, std::string> body { readFdBounded(fd.get(), maxBytes, pathStr) };
    if (!body.has_value()) {
        return std::unexpected(body.error());
    }
    return std::optional<std::string> { *body };
}

/// @satisfies VICTORIOS-LINEEDIT-024
std::expected<void, std::string> writeFileAtomicPrivate(std::string_view path, std::string_view content)
{
    const std::string pathStr { path };
    ensurePrivateParentDir(std::filesystem::path(pathStr).parent_path());
    std::string tmpPath;
    const std::expected<int, std::string> fdRes { openPrivateTempFile(pathStr, tmpPath) };
    if (!fdRes.has_value()) {
        return std::unexpected(fdRes.error());
    }
    ScopedFd fd(*fdRes);
    if (!writeAllRetrying(fd.get(), content)) {
        fd.reset();
        unlinkTempQuietly(tmpPath);
        return std::unexpected("failed to write temporary file: " + pathStr);
    }
    const int syncRc { ::fsync(fd.get()) };
    if ((syncRc != 0) && (errno != EINVAL) && (errno != EROFS)) {
        fd.reset();
        unlinkTempQuietly(tmpPath);
        return std::unexpected("failed to sync temporary file: " + pathStr);
    }
    fd.reset();
    if (::rename(tmpPath.c_str(), pathStr.c_str()) != 0) {
        unlinkTempQuietly(tmpPath);
        return std::unexpected("failed to rename temporary file into place: " + pathStr);
    }
    return {};
}

/// @satisfies VICTORIOS-LINEEDIT-024
bool constantTimeEquals(std::string_view lhs, std::string_view rhs) noexcept
{
    if (lhs.size() != rhs.size()) {
        return false;
    }
    unsigned int diff { 0U };
    for (std::size_t i { 0U }; i < lhs.size(); ++i) {
        const unsigned int a { static_cast<unsigned int>(static_cast<std::uint8_t>(lhs[i])) };
        const unsigned int b { static_cast<unsigned int>(static_cast<std::uint8_t>(rhs[i])) };
        diff |= (a ^ b);
    }
    return diff == 0U;
}

/// @satisfies VICTORIOS-LINEEDIT-024
std::string sanitiseTerminalText(std::string_view text)
{
    std::string out;
    out.reserve(text.size());
    for (std::size_t i { 0U }; i < text.size(); ++i) {
        const std::uint8_t byte { static_cast<std::uint8_t>(text[i]) };
        if (isUtf8C1Control(text, i)) {
            out.push_back('?');
            ++i;
            continue;
        }
        if ((byte < 0x20U) || (byte == 0x7FU)) {
            out.push_back('?');
            continue;
        }
        out.push_back(text[i]);
    }
    return out;
}

} // namespace lineedit
