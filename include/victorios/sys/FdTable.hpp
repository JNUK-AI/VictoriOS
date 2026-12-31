#pragma once

#include <stddef.h>
#include <stdint.h>

/// @brief POSIX personality file descriptor and process management primitives.
namespace victorios::sys {

/// @brief Maximum open file descriptors tracked per POSIX process.
inline constexpr size_t kMaxFds = 288U;

/// @brief Backend resource kind referenced by one open file descriptor entry.
/// @satisfies POSIX-2024-FD-001-01
enum class FdKind : uint8_t {
    /// @brief Unallocated file descriptor slot.
    Closed = 0U,
    /// @brief Standard console character device (/dev/console).
    Console = 1U,
    /// @brief Open Virtual File System (VFS) node backed by vfs.elf.
    VfsFile = 2U,
    /// @brief Read end of an open POSIX pipe.
    PipeRead = 3U,
    /// @brief Write end of an open POSIX pipe.
    PipeWrite = 4U,
    /// @brief Open directory stream backed by `VfsCore`.
    Directory = 5U,
    /// @brief Loopback socket descriptor managed by `posix.elf`.
    Socket = 6U,
    /// @brief Virtual `/proc` directory descriptor generated inside `posix.elf`.
    ProcDir = 7U,
    /// @brief Virtual `/proc` pseudo-file descriptor generated inside `posix.elf`.
    ProcFile = 8U,
    /// @brief Hardware Complementary Metal-Oxide-Semiconductor (`CMOS`) Real-Time Clock (`RTC`) character device
    /// (`/dev/rtc`, `/dev/rtc0`).
    Rtc = 9U,
    /// @brief Pseudo-Terminal (`PTY`) master File Descriptor (`FD`) opened from `/dev/ptmx`.
    PtyMaster = 10U,
    /// @brief Pseudo-Terminal (`PTY`) slave Teletype (`TTY`) descriptor opened on `/dev/pts/N`.
    PtySlave = 11U,
    /// @brief Named shared memory object descriptor managed by `posix.elf`.
    Shm = 12U,
    /// @brief Linear framebuffer scanout device descriptor (`/dev/fb0`).
    Framebuffer = 13U,
    /// @brief Raw keyboard and `PS/2` mouse input stream descriptor (`/dev/input0`).
    InputDevice = 14U,
    /// @brief Pollable external Ring-3 `VFS` mount-provider descriptor.
    MountProvider = 15U,
    /// @brief `HDA` `PCM` audio stream character device descriptor (`/dev/audio0`).
    /// @satisfies VICTORIOS-SRV-POSIX-001-77
    AudioDevice = 16U,
    /// @brief `GPU` compute and scanout character device descriptor (`/dev/gpu*`, `/dev/ellesmere0`).
    /// @satisfies VICTORIOS-SRV-POSIX-001-78
    GpuDevice = 17U
};

/// @brief Seek origin constant matching `SEEK_SET`.
inline constexpr int32_t kSeekSet = 0;

/// @brief Seek origin constant matching `SEEK_CUR`.
inline constexpr int32_t kSeekCur = 1;

/// @brief Seek origin constant matching `SEEK_END`.
inline constexpr int32_t kSeekEnd = 2;

/// @brief Per-descriptor state stored inside a process FdTable.
/// @satisfies POSIX-2024-FD-001-01
struct FdEntry {
    /// @brief Resource type bound to this descriptor slot.
    FdKind kind { FdKind::Closed };
    /// @brief Backend VFS node index or pipe identifier.
    int32_t backendId { -1 };
    /// @brief Current byte seek offset for regular VFS files.
    uint64_t offset { 0ULL };
    /// @brief Open mode flags saved when the descriptor was opened.
    uint32_t flags { 0U };
    /// @brief Close-on-exec flag cleared on closeOnExec().
    bool cloexec { false };
    /// @brief Close-on-fork flag closed in child on cloneFrom().
    bool clofork { false };
};

/// @brief Fixed-capacity per-process file descriptor table with dup and fork cloning.
/// @satisfies POSIX-2024-FD-001-01
class FdTable {
public:
    /// @brief Construct an empty FdTable with all descriptor slots closed.
    constexpr FdTable() noexcept = default;

    /// @brief Reset all slots and open standard input, output, and error on Console.
    // misra-cpp23-exempt: MISRA-M23-019 (constexpr-cpp23) - mutates state via member call, reference, or local pointer
    constexpr void initializeStdio() noexcept
    {
        for (size_t i = 0U; i < kMaxFds; ++i)
            m_entries[i] = FdEntry {};

        m_entries[0] = FdEntry { FdKind::Console, -1, 0ULL, 0U, false };
        m_entries[1] = FdEntry { FdKind::Console, -1, 0ULL, 1U, false };
        m_entries[2] = FdEntry { FdKind::Console, -1, 0ULL, 1U, false };
    }

    /// @brief Assign entry to the lowest-numbered closed descriptor slot.
    /// @param entry Non-Closed FdEntry descriptor to store.
    /// @return Non-negative file descriptor number, or -1 on invalid input or full table.
    // misra-cpp23-exempt: MISRA-M23-019 (constexpr-cpp23) - mutates state via member call, reference, or local pointer
    constexpr int32_t allocate(const FdEntry& entry) noexcept
    {
        if (entry.kind == FdKind::Closed)
            return -1;
        for (size_t i = 0U; i < kMaxFds; ++i) {
            if (m_entries[i].kind == FdKind::Closed) {
                m_entries[i] = entry;
                return static_cast<int32_t>(i);
            }
        }
        return -1;
    }

    /// @brief Look up a mutable pointer to an open file descriptor slot.
    /// @param fd Zero-based descriptor index smaller than kMaxFds.
    /// @return Pointer to open FdEntry, or nullptr when closed or out of bounds.
    // misra-cpp23-exempt: MISRA-M23-019 (constexpr-cpp23) - returns mutable pointer to internal storage
    constexpr FdEntry* get(int32_t fd) noexcept
    {
        if ((fd < 0) || (static_cast<size_t>(fd) >= kMaxFds))
            return nullptr;
        FdEntry& slot = m_entries[static_cast<size_t>(fd)];
        return slot.kind != FdKind::Closed ? &slot : nullptr;
    }

    /// @brief Look up a read-only pointer to an open file descriptor slot.
    /// @param fd Zero-based descriptor index smaller than kMaxFds.
    /// @return Const pointer to open FdEntry, or nullptr when closed or out of bounds.
    constexpr const FdEntry* getConst(int32_t fd) const noexcept
    {
        if ((fd < 0) || (static_cast<size_t>(fd) >= kMaxFds))
            return nullptr;
        const FdEntry& slot = m_entries[static_cast<size_t>(fd)];
        return slot.kind != FdKind::Closed ? &slot : nullptr;
    }

    /// @brief Duplicate oldFd onto the lowest-numbered unused descriptor slot.
    /// @param oldFd Existing open file descriptor index.
    /// @return New file descriptor index, or -1 when oldFd is closed or table is full.
    constexpr int32_t dup(int32_t oldFd) noexcept
    {
        const FdEntry* src = getConst(oldFd);
        if (src == nullptr)
            return -1;
        FdEntry copy = *src;
        copy.cloexec = false;
        return allocate(copy);
    }

    /// @brief Duplicate oldFd directly onto newFd, replacing any prior descriptor at newFd.
    /// @param oldFd Existing open file descriptor index.
    /// @param newFd Target file descriptor slot smaller than kMaxFds.
    /// @return Target descriptor index newFd, or -1 on invalid arguments.
    constexpr int32_t dup2(int32_t oldFd, int32_t newFd) noexcept
    {
        const FdEntry* src = getConst(oldFd);
        if ((src == nullptr) || (newFd < 0) || (static_cast<size_t>(newFd) >= kMaxFds))
            return -1;
        if (oldFd == newFd)
            return newFd;
        FdEntry copy                          = *src;
        copy.cloexec                          = false;
        m_entries[static_cast<size_t>(newFd)] = copy;
        return newFd;
    }

    /// @brief Close an open file descriptor slot.
    /// @param fd Zero-based descriptor index.
    /// @return True when an open descriptor was closed, or false when already closed or invalid.
    constexpr bool close(int32_t fd) noexcept
    {
        FdEntry* slot = get(fd);
        if (slot == nullptr)
            return false;
        *slot = FdEntry {};
        return true;
    }

    /// @brief Duplicate oldFd onto the lowest unused slot >= minFd.
    /// @param oldFd Existing open file descriptor index.
    /// @param minFd Minimum acceptable target file descriptor slot.
    /// @return New file descriptor index, or -1 on invalid arguments or full table.
    constexpr int32_t dupFrom(int32_t oldFd, int32_t minFd) noexcept
    {
        return dupFromWithFlags(oldFd, minFd, false, false);
    }

    /// @brief Duplicate `oldFd` onto the lowest unused slot `>= minFd` with descriptor flags.
    /// @param oldFd Existing open file descriptor index.
    /// @param minFd Minimum acceptable target file descriptor slot.
    /// @param setCloexec True to set `cloexec` on the duplicated descriptor.
    /// @param setClofork True to set `clofork` on the duplicated descriptor.
    /// @return New file descriptor index, or `-1` on invalid arguments or full table.
    constexpr int32_t dupFromWithFlags(int32_t oldFd, int32_t minFd, bool setCloexec, bool setClofork) noexcept
    {
        const FdEntry* src = getConst(oldFd);
        if ((src == nullptr) || (minFd < 0) || (static_cast<size_t>(minFd) >= kMaxFds))
            return -1;
        for (size_t i = static_cast<size_t>(minFd); i < kMaxFds; ++i) {
            if (m_entries[i].kind == FdKind::Closed) {
                FdEntry copy = *src;
                copy.cloexec = setCloexec;
                copy.clofork = setClofork;
                m_entries[i] = copy;
                return static_cast<int32_t>(i);
            }
        }
        return -1;
    }

    /// @brief Atomically duplicate `oldFd` onto `newFd` with `cloexec` and `clofork` flags.
    /// @param oldFd Existing open file descriptor index.
    /// @param newFd Target file descriptor index (must differ from `oldFd`).
    /// @param setCloexec True to set `cloexec` on `newFd`.
    /// @param setClofork True to set `clofork` on `newFd`.
    /// @return `newFd` on success, or `-1` on invalid arguments.
    constexpr int32_t dup3(int32_t oldFd, int32_t newFd, bool setCloexec, bool setClofork) noexcept
    {
        const FdEntry* src = getConst(oldFd);
        if ((src == nullptr) || (newFd < 0) || (static_cast<size_t>(newFd) >= kMaxFds) || (oldFd == newFd))
            return -1;
        FdEntry copy                          = *src;
        copy.cloexec                          = setCloexec;
        copy.clofork                          = setClofork;
        m_entries[static_cast<size_t>(newFd)] = copy;
        return newFd;
    }

    /// @brief Update the seek byte offset on an open regular file descriptor.
    /// @param fd Open file descriptor index.
    /// @param offset Signed byte delta relative to whence.
    /// @param whence Origin (`kSeekSet`, `kSeekCur`, or `kSeekEnd`).
    /// @param fileSize Total regular file length in bytes for `kSeekEnd`.
    /// @return Resulting non-negative byte offset, or negative errno (`-EBADF`, `-ESPIPE`, `-EINVAL`).
    constexpr int64_t seek(int32_t fd, int64_t offset, int32_t whence, uint64_t fileSize) noexcept
    {
        FdEntry* slot = get(fd);
        if (slot == nullptr)
            return -9LL;
        if ((slot->kind == FdKind::PipeRead) || (slot->kind == FdKind::PipeWrite) || (slot->kind == FdKind::Console)
            || (slot->kind == FdKind::Socket))
            return -29LL;
        int64_t base = 0LL;
        if (whence == kSeekSet)
            base = 0LL;
        else if (whence == kSeekCur)
            base = static_cast<int64_t>(slot->offset);
        else if (whence == kSeekEnd)
            base = static_cast<int64_t>(fileSize);
        else
            return -22LL;

        const int64_t next = base + offset;
        if (next < 0LL)
            return -22LL;
        slot->offset = static_cast<uint64_t>(next);
        return next;
    }

    /// @brief Copy open descriptors from `parent`, closing entries marked `clofork`.
    /// @param parent Parent process FdTable cloned during fork.
    // misra-cpp23-exempt: MISRA-M23-019 (constexpr-cpp23) - mutates state via member call, reference, or local pointer
    constexpr void cloneFrom(const FdTable& parent) noexcept
    {
        for (size_t i = 0U; i < kMaxFds; ++i) {
            if ((parent.m_entries[i].kind != FdKind::Closed) && parent.m_entries[i].clofork)
                m_entries[i] = FdEntry {};
            else
                m_entries[i] = parent.m_entries[i];
        }
    }

    /// @brief Close every open file descriptor marked with cloexec.
    // misra-cpp23-exempt: MISRA-M23-019 (constexpr-cpp23) - mutates state via member call, reference, or local pointer
    constexpr void closeOnExec() noexcept
    {
        for (size_t i = 0U; i < kMaxFds; ++i) {
            if ((m_entries[i].kind != FdKind::Closed) && m_entries[i].cloexec)
                m_entries[i] = FdEntry {};
        }
    }

    /// @brief Count how many descriptors are currently open inside this table.
    /// @return Active open descriptor count.
    constexpr size_t openCount() const noexcept
    {
        size_t count = 0U;
        for (size_t i = 0U; i < kMaxFds; ++i) {
            if (m_entries[i].kind != FdKind::Closed)
                ++count;
        }
        return count;
    }

private:
    /// @brief Fixed descriptor slot array.
    FdEntry m_entries[kMaxFds] {};
};

} // namespace victorios::sys
