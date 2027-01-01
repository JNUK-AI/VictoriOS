// REQ-007, REQ-009, REQ-010, REQ-011 / GGUF-002.
#include "gguf/MappedFile.hpp"

#include <bit>
#include <cerrno>
#include <cstdint>
#include <fcntl.h>
#include <string>
#include <sys/mman.h>
#include <sys/stat.h>
#ifdef __linux__
#include <sys/vfs.h>
#endif
#include <unistd.h>
#include <utility>

namespace gguf {

namespace {

/// @brief Detects whether open descriptor `fd` resides on OpenZFS (`ZFS_SUPER_MAGIC = 0x2FC12FC1`).
/// @param[in] fd Open POSIX file descriptor.
/// @return `true` on Linux when `fstatfs()` reports OpenZFS, else `false`.
/// @throws None (noexcept).
/// @satisfies GGUF-002-02
[[nodiscard]] bool detectZfsFd(int fd) noexcept
{
#ifdef __linux__
    struct statfs sfs {};
    if (::fstatfs(fd, &sfs) == 0)
        return static_cast<std::uint64_t>(sfs.f_type) == 0x2FC12FC1ULL;
#else
    (void)fd;
#endif
    return false;
}

} // namespace

// misra-cpp23-exempt: MISRA-M23-019 (static-call-operator) - static factory method cannot be const-qualified
std::expected<MappedFile, ErrorCode> MappedFile::openReadOnly(std::string_view path)
{
    if (path.empty() || (path.find('\0') != std::string_view::npos))
        return std::unexpected(ErrorCode::IoError);
    std::string pathStr(path);
    const int fd = ::open(pathStr.c_str(), O_RDONLY | O_CLOEXEC | O_NONBLOCK);
    if (fd < 0)
        return std::unexpected(ErrorCode::IoError);

    struct stat st {};
    if ((::fstat(fd, &st) != 0) || !S_ISREG(st.st_mode)) {
        ::close(fd);
        return std::unexpected(ErrorCode::IoError);
    }

    if (st.st_size <= 0) {
        ::close(fd);
        return std::unexpected(ErrorCode::EmptyFile);
    }

    const std::size_t fileSize = static_cast<std::size_t>(st.st_size);
    // POSIX.1-2017 / GGUF-002: read-only private mapping avoids copying multi-GB weights.
    void* mapped = ::mmap(nullptr, fileSize, PROT_READ, MAP_PRIVATE, fd, 0);

    const void* const mapFailed = std::bit_cast<const void*>(static_cast<std::intptr_t>(-1));
    if (mapped == mapFailed) {
        ::close(fd);
        return std::unexpected(ErrorCode::IoError);
    }

    return MappedFile(mapped, fileSize, fd, detectZfsFd(fd));
}

MappedFile::~MappedFile() noexcept
{
    if ((m_data != nullptr))
        ::munmap(m_data, m_size);
    if (m_fd >= 0)
        ::close(m_fd);
}

MappedFile::MappedFile(MappedFile&& other) noexcept
    : m_data(std::exchange(other.m_data, nullptr))
    , m_size(std::exchange(other.m_size, 0))
    , m_fd(std::exchange(other.m_fd, -1))
    , m_isZfs(std::exchange(other.m_isZfs, false))
{
}

MappedFile& MappedFile::operator=(MappedFile&& other) noexcept
{
    if (this != &other) {
        if ((m_data != nullptr))
            ::munmap(m_data, m_size);
        if (m_fd >= 0)
            ::close(m_fd);
        m_data  = std::exchange(other.m_data, nullptr);
        m_size  = std::exchange(other.m_size, 0);
        m_fd    = std::exchange(other.m_fd, -1);
        m_isZfs = std::exchange(other.m_isZfs, false);
    }
    return *this;
}

std::span<const std::byte> MappedFile::bytes() const noexcept
{
    if (!(m_data != nullptr))
        return {};
    return { static_cast<const std::byte*>(m_data), m_size };
}

void MappedFile::adviseRandom() const noexcept
{
    if ((m_data == nullptr) || (m_size == 0U))
        return;
    // POSIX.1-2024 / GGUF-002: suppress kernel sequential readahead on random-access weight tables (e.g. PLE).
    (void)::madvise(m_data, m_size, MADV_RANDOM);
}

void MappedFile::releaseRange(std::span<const std::byte> range) const noexcept
{
    if ((m_data == nullptr) || (m_fd < 0) || range.empty())
        return;
    const std::uintptr_t baseAddr  = std::bit_cast<std::uintptr_t>(m_data);
    const std::uintptr_t startAddr = std::bit_cast<std::uintptr_t>(range.data());
    if ((startAddr < baseAddr) || ((startAddr - baseAddr) > m_size)
        || (range.size() > (m_size - (startAddr - baseAddr))))
        return;
    const long rawPageSize = ::sysconf(_SC_PAGESIZE);
    std::size_t pageSize   = (rawPageSize > 0) ? static_cast<std::size_t>(rawPageSize) : 4096U;
    if ((pageSize & (pageSize - 1U)) != 0U)
        pageSize = 4096U;
    const std::size_t offset       = static_cast<std::size_t>(startAddr - baseAddr);
    const std::size_t alignedStart = (offset + pageSize - 1U) & ~(pageSize - 1U);
    const std::size_t alignedEnd   = (offset + range.size()) & ~(pageSize - 1U);
    if (alignedEnd <= alignedStart)
        return;
    const std::size_t alignedLen = alignedEnd - alignedStart;
    void* const alignedPtr       = static_cast<std::byte*>(m_data) + alignedStart;
    // POSIX.1-2024 / GGUF-002: unmap active PTEs before fadvise so OpenZFS drops clean VFS pages immediately.
    (void)::madvise(alignedPtr, alignedLen, MADV_DONTNEED);
#if defined(POSIX_FADV_DONTNEED)
    (void)::posix_fadvise(m_fd, static_cast<off_t>(alignedStart), static_cast<off_t>(alignedLen), POSIX_FADV_DONTNEED);
#endif
}

bool MappedFile::readSubspan(std::span<const std::byte> range, std::span<std::byte> dst) const noexcept
{
    if ((m_data == nullptr) || (m_fd < 0) || (range.size() != dst.size()))
        return false;
    if (range.empty())
        return true;
    const std::uintptr_t baseAddr  = std::bit_cast<std::uintptr_t>(m_data);
    const std::uintptr_t startAddr = std::bit_cast<std::uintptr_t>(range.data());
    if ((startAddr < baseAddr) || ((startAddr - baseAddr) > m_size)
        || (range.size() > (m_size - (startAddr - baseAddr))))
        return false;
    const std::size_t fileOff = static_cast<std::size_t>(startAddr - baseAddr);
    std::size_t done          = 0;
    while (done < dst.size()) {
        const ssize_t n = ::pread(m_fd, dst.data() + done, dst.size() - done, static_cast<off_t>(fileOff + done));
        if (n < 0) {
            if (errno == EINTR)
                continue;
            return false;
        }
        if (n == 0)
            return false;
        done += static_cast<std::size_t>(n);
    }
    return true;
}

} // namespace gguf
