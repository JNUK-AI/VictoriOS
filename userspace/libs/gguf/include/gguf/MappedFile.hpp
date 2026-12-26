#pragma once

#include "gguf/Types.hpp"

#include <cstddef>
#include <expected>
#include <span>
#include <string_view>

namespace gguf {

/// @brief Move-only RAII wrapper over a read-only POSIX `mmap` file mapping (`REQ-009`, `GGUF-002`).
/// @details Uses direct POSIX syscalls (`open`, `fstat`, `mmap`, `munmap`) with zero third-party
///          libraries (`REQ-007`, `POSIX.1-2017`). Calls `munmap` automatically on scope exit
///          (`ClosedUnmappedInv` in `lib/gguf/model/GgufLoader.tla`).
/// @satisfies GGUF-002-01
class MappedFile {
public:
    /// @brief Opens `path` read-only and maps its full contents with `PROT_READ | MAP_PRIVATE`.
    /// @details Rejects empty files (`EmptyFile`) and propagates POSIX failures as `IoError`.
    /// @param[in] path Null-terminated-compatible filesystem path view.
    /// @return Owned `MappedFile` handle on success, or `ErrorCode`.
    /// @throws std::bad_alloc when copying `path` into a null-terminated `std::string` fails.
    [[nodiscard]] static std::expected<MappedFile, ErrorCode> openReadOnly(std::string_view path);

    /// @brief Unmaps the file mapping when active (`ClosedUnmappedInv`).
    /// @throws None (noexcept).
    ~MappedFile() noexcept;

    /// @brief Deleted copy constructor (mapping owns unique OS descriptor).
    MappedFile(const MappedFile&) = delete;
    /// @brief Deleted copy assignment operator (mapping owns unique OS descriptor).
    MappedFile& operator=(const MappedFile&) = delete;

    /// @brief Transfers ownership of the mapping from `other`.
    /// @param[in,out] other Source mapping (left empty after move).
    /// @throws None (noexcept).
    MappedFile(MappedFile&& other) noexcept;

    /// @brief Replaces this mapping with `other`, unmapping any previous region first.
    /// @param[in,out] other Source mapping (left empty after move).
    /// @return Reference to `*this`.
    /// @throws None (noexcept).
    MappedFile& operator=(MappedFile&& other) noexcept;

    /// @brief Returns a read-only byte span over the mapped file contents.
    /// @return Mapped byte span (empty when moved-from).
    /// @throws None (noexcept).
    [[nodiscard]] std::span<const std::byte> bytes() const noexcept;

    /// @brief Advises the OS kernel to disable sequential readahead on random-access regions (`REQ-009`, `REQ-019`,
    /// `GGUF-002`).
    /// @details Issues `madvise(MADV_RANDOM)` over the active mapping (`POSIX.1-2024`). Safe no-op on
    ///          empty or moved-from mappings.
    /// @throws None (noexcept).
    void adviseRandom() const noexcept;

    /// @brief Releases full interior page-cache pages backing `range` after GPU upload (`REQ-009`, `REQ-019`,
    /// `GGUF-002`).
    /// @details Aligns `range` strictly inward to OS page boundaries so shared boundary pages are never
    ///          disturbed, then issues `madvise(MADV_DONTNEED)` followed by `posix_fadvise(POSIX_FADV_DONTNEED)`
    ///          so OpenZFS/Linux VFS drops clean cached pages (`POSIX.1-2024`).
    /// @param[in] range Read-only sub-span within `bytes()` to reclaim after device upload.
    /// @throws None (noexcept).
    void releaseRange(std::span<const std::byte> range) const noexcept;

    /// @brief Reports whether the backing file resides on OpenZFS (`REQ-019`, `GGUF-002`).
    /// @return `true` when Linux `fstatfs()` reports `ZFS_SUPER_MAGIC` (`0x2FC12FC1`), else `false`.
    /// @throws None (noexcept).
    [[nodiscard]] bool isZfs() const noexcept
    {
        return m_isZfs;
    }

    /// @brief Reads bytes corresponding to `range` directly via POSIX `pread()` (`REQ-019`, `GGUF-002`).
    /// @details Allows random-access lookups on OpenZFS to hit the Adaptive Replacement Cache (ARC) directly
    ///          without VFS double-caching (`POSIX.1-2024`).
    /// @param[in] range Read-only sub-span within `bytes()` identifying the file offset and byte length.
    /// @param[out] dst Destination buffer whose size must equal `range.size()`.
    /// @return `true` when all requested bytes were read, `false` on bounds or I/O failure.
    /// @throws None (noexcept).
    [[nodiscard]] bool readSubspan(std::span<const std::byte> range, std::span<std::byte> dst) const noexcept;

    /// @brief Returns the size of the mapped region in bytes.
    /// @return Mapping byte length.
    /// @throws None (noexcept).
    [[nodiscard]] std::size_t size() const noexcept
    {
        return m_size;
    }

private:
    /// @brief Constructs a `MappedFile` owning an active mapping and its open read-only descriptor.
    /// @param[in] data Pointer returned by `mmap`.
    /// @param[in] size Byte length of the mapping.
    /// @param[in] fd Open read-only POSIX file descriptor backing the mapping.
    /// @param[in] isZfs `true` when the backing filesystem is OpenZFS.
    /// @throws None (noexcept).
    MappedFile(void* data, std::size_t size, int fd, bool isZfs) noexcept
        : m_data(data)
        , m_size(size)
        , m_fd(fd)
        , m_isZfs(isZfs)
    {
    }

    void* m_data { nullptr }; ///< Pointer to the `mmap` region, or `nullptr` if unmapped.
    std::size_t m_size { 0 }; ///< Length of the mapped region in bytes.
    int m_fd { -1 }; ///< Owned read-only file descriptor for `posix_fadvise`/`pread`, or `-1` when closed.
    bool m_isZfs { false }; ///< `true` when backing file resides on OpenZFS (`f_type == 0x2FC12FC1`).
};

} // namespace gguf
