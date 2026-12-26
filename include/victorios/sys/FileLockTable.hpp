#pragma once

#include "victorios/abi/Syscall.hpp"

#include <stddef.h>
#include <stdint.h>

/// @brief POSIX advisory byte-range record locks keyed by file and process.
namespace victorios::sys {

/// @brief Maximum concurrent advisory record locks tracked across all processes.
inline constexpr size_t kMaxFileLocks = 64U;

/// @brief Advisory lock type matching `F_RDLCK`, `F_WRLCK`, and `F_UNLCK`.
/// @satisfies VICTORIOS-SRV-VFS-001-06
enum class FileLockType : int16_t {
    /// @brief Read lock (`F_RDLCK`).
    Read = 0,
    /// @brief Write lock (`F_WRLCK`).
    Write = 1,
    /// @brief Unlock marker (`F_UNLCK`).
    Unlock = 2
};

/// @brief One advisory byte-range lock record.
/// @satisfies VICTORIOS-SRV-VFS-001-06
struct FileLock {
    /// @brief True when this slot holds an active lock.
    bool used { false };
    /// @brief Device identifier (`st_dev`) of the locked file.
    uint64_t dev { 0ULL };
    /// @brief Inode number (`st_ino`) of the locked file.
    uint64_t ino { 0ULL };
    /// @brief Process identifier owning the lock.
    int32_t pid { 0 };
    /// @brief Lock type (`FileLockType`).
    int16_t type { static_cast<int16_t>(FileLockType::Unlock) };
    /// @brief First locked byte offset (`SEEK_SET` absolute).
    int64_t start { 0LL };
    /// @brief Locked byte count, or zero for "through end of file".
    int64_t len { 0LL };
};

/// @brief Fixed-capacity advisory record lock table with range split and merge.
/// @satisfies VICTORIOS-SRV-VFS-001-06
class FileLockTable {
public:
    /// @brief Construct an empty lock table.
    constexpr FileLockTable() noexcept = default;

    /// @brief Compute the exclusive end offset of a lock range.
    /// @param start First locked byte offset.
    /// @param len Locked byte count, or zero for "through end of file".
    /// @return Exclusive end offset, clamped to a large sentinel for open-ended ranges.
    static constexpr int64_t rangeEnd(int64_t start, int64_t len) noexcept
    {
        if (len <= 0LL)
            return kRangeInf;
        if (start > kRangeInf - len)
            return kRangeInf;
        return start + len;
    }

    /// @brief Test whether two byte ranges overlap.
    /// @param s1 First range start.
    /// @param l1 First range length (zero means open-ended).
    /// @param s2 Second range start.
    /// @param l2 Second range length (zero means open-ended).
    /// @return True when the ranges share at least one byte.
    static constexpr bool rangesOverlap(int64_t s1, int64_t l1, int64_t s2, int64_t l2) noexcept
    {
        return (s1 < rangeEnd(s2, l2)) && (s2 < rangeEnd(s1, l1));
    }

    /// @brief Test whether two locks conflict under `POSIX` advisory rules.
    /// @param a First lock candidate.
    /// @param b Existing lock.
    /// @return True when different processes hold incompatible overlapping locks.
    static constexpr bool locksConflict(const FileLock& a, const FileLock& b) noexcept
    {
        if ((a.dev != b.dev) || (a.ino != b.ino) || (a.pid == b.pid))
            return false;
        if (!rangesOverlap(a.start, a.len, b.start, b.len))
            return false;
        const bool aWrite = a.type == static_cast<int16_t>(FileLockType::Write);
        const bool bWrite = b.type == static_cast<int16_t>(FileLockType::Write);
        return aWrite || bWrite;
    }

    /// @brief Find the first existing lock conflicting with a candidate.
    /// @param cand Candidate lock (pid and type set).
    /// @param outConflict Output conflicting lock record.
    /// @return True when a conflict exists and outConflict was filled.
    bool findConflict(const FileLock& cand, FileLock& outConflict) const noexcept
    {
        for (size_t i = 0U; i < kMaxFileLocks; ++i) {
            const FileLock& lock = m_locks[i];
            if (!lock.used)
                continue;
            if (locksConflict(cand, lock)) {
                outConflict = lock;
                return true;
            }
        }
        return false;
    }

    /// @brief Allocate a free lock slot.
    /// @return Pointer to a zeroed slot, or nullptr when the table is full.
    // misra-cpp23-exempt: MISRA-M23-019 (constexpr-cpp23) - returns mutable pointer to internal storage
    FileLock* allocSlot() noexcept
    {
        for (size_t i = 0U; i < kMaxFileLocks; ++i) {
            if (!m_locks[i].used) {
                m_locks[i] = FileLock {};
                return &m_locks[i];
            }
        }
        return nullptr;
    }

    /// @brief Parameters identifying a byte-range file lock request.
    /// @satisfies VICTORIOS-SRV-VFS-001-06
    struct LockRequest {
        /// @brief Device identifier of the target file.
        uint64_t dev { 0ULL };
        /// @brief Inode number of the target file.
        uint64_t ino { 0ULL };
        /// @brief Owning or querying process identifier.
        int32_t pid { 0 };
        /// @brief Lock type (`F_RDLCK`, `F_WRLCK`, or `F_UNLCK`).
        int16_t type { 0 };
        /// @brief Absolute start offset in bytes.
        int64_t start { 0LL };
        /// @brief Byte count, or zero for through end of file.
        int64_t len { 0LL };
    };

    /// @brief Handle `F_SETLK` or `F_SETLKW` for one process on one byte range.
    /// @param req Lock target, owner, type, and byte range.
    /// @param blocking True for `F_SETLKW` semantics (self-cycle gives `EDEADLK`).
    /// @param outConflict Output conflicting lock when the call fails.
    /// @return Zero on success, `kErrAgain` on conflict, `kErrDeadlk` on self-cycle, or `kErrInvalidArg`/`kErrNoMem`.
    int64_t setLock(const LockRequest& req, bool blocking, FileLock& outConflict) noexcept
    {
        if ((req.start < 0LL) || (req.len < 0LL))
            return victorios::abi::kErrInvalidArg;
        if (req.type == static_cast<int16_t>(FileLockType::Unlock))
            return unlock(req.dev, req.ino, req.pid, req.start, req.len);

        FileLock cand {};
        cand.dev   = req.dev;
        cand.ino   = req.ino;
        cand.pid   = req.pid;
        cand.type  = req.type;
        cand.start = req.start;
        cand.len   = req.len;

        FileLock conflict {};
        if (findConflict(cand, conflict)) {
            outConflict = conflict;
            if (blocking && (conflict.pid == req.pid))
                return victorios::abi::kErrDeadlk;
            return victorios::abi::kErrAgain;
        }

        // Merge with or replace this process's own overlapping locks first.
        // misra-cpp23-exempt: MISRA-M23-039 (best-effort-cleanup) - best-effort resource rollback on cleanup path
        (void)unlock(req.dev, req.ino, req.pid, req.start, req.len);
        FileLock* slot = allocSlot();
        if (slot == nullptr)
            return victorios::abi::kErrNoMem;
        *slot      = cand;
        slot->used = true;
        ++m_activeCount;
        return 0LL;
    }

    /// @brief Handle `F_GETLK`: report the first conflicting lock or `F_UNLCK`.
    /// @param req Lock target, querying process, type, and byte range.
    /// @param out Output lock record; `type` becomes `F_UNLCK` when no conflict.
    /// @return Zero on success, or `kErrInvalidArg`.
    int64_t getLock(const LockRequest& req, FileLock& out) const noexcept
    {
        if ((req.start < 0LL) || (req.len < 0LL))
            return victorios::abi::kErrInvalidArg;
        FileLock cand {};
        cand.dev   = req.dev;
        cand.ino   = req.ino;
        cand.pid   = req.pid;
        cand.type  = req.type;
        cand.start = req.start;
        cand.len   = req.len;
        FileLock conflict {};
        if (findConflict(cand, conflict)) {
            out = conflict;
        } else {
            out      = FileLock {};
            out.type = static_cast<int16_t>(FileLockType::Unlock);
        }
        return 0LL;
    }

    /// @brief Remove the overlap of [start, start+len) from every lock of one process.
    /// @param dev Device identifier of the file.
    /// @param ino Inode number of the file.
    /// @param pid Owning process identifier.
    /// @param start Absolute start offset of the unlock range.
    /// @param len Byte count, or zero for through end of file.
    /// @return Zero on success, or `kErrInvalidArg`.
    int64_t unlock(uint64_t dev, uint64_t ino, int32_t pid, int64_t start, int64_t len) noexcept
    {
        if ((start < 0LL) || (len < 0LL))
            return victorios::abi::kErrInvalidArg;
        const int64_t uEnd = rangeEnd(start, len);
        for (size_t i = 0U; i < kMaxFileLocks; ++i) {
            FileLock& lock = m_locks[i];
            if (!lock.used || (lock.dev != dev) || (lock.ino != ino) || (lock.pid != pid))
                continue;
            if (!rangesOverlap(lock.start, lock.len, start, len))
                continue;
            trimOrSplitLock(lock, start, uEnd);
        }
        return 0LL;
    }

private:
    /// @brief Trim or split one overlapping lock slot around the unlocked range `[start, uEnd)`.
    /// @param lock Mutable lock slot to trim or release.
    /// @param start Start offset of the unlocked region.
    /// @param uEnd Exclusive end offset of the unlocked region, or `kRangeInf`.
    void trimOrSplitLock(FileLock& lock, int64_t start, int64_t uEnd) noexcept
    {
        const FileLock orig    = lock;
        const int64_t lEnd     = rangeEnd(orig.start, orig.len);
        const bool keepLeft    = orig.start < start;
        const bool keepRight   = (uEnd != kRangeInf) && (lEnd > uEnd);
        const int64_t leftLen  = keepLeft ? (start - orig.start) : 0LL;
        const int64_t rightLen = (lEnd == kRangeInf) ? 0LL : (lEnd - uEnd);
        if (!keepRight) {
            lock = FileLock {};
            if (m_activeCount > 0U)
                --m_activeCount;
        } else {
            lock.start = uEnd;
            lock.len   = rightLen;
        }
        if (keepLeft) {
            FileLock* left = allocSlot();
            if (left != nullptr) {
                *left      = orig;
                left->used = true;
                left->len  = leftLen;
                ++m_activeCount;
            }
        }
    }

public:
    /// @brief Release every lock held by one process on one file (close semantics).
    /// @param dev Device identifier of the file.
    /// @param ino Inode number of the file.
    /// @param pid Owning process identifier.
    void releaseFile(uint64_t dev, uint64_t ino, int32_t pid) noexcept
    {
        for (size_t i = 0U; i < kMaxFileLocks; ++i) {
            FileLock& lock = m_locks[i];
            if (lock.used && (lock.dev == dev) && (lock.ino == ino) && (lock.pid == pid)) {
                lock.used = false;
                lock      = FileLock {};
                if (m_activeCount > 0U)
                    --m_activeCount;
            }
        }
    }

    /// @brief Release every lock held by one process (process exit semantics).
    /// @param pid Terminating process identifier.
    void releaseProcess(int32_t pid) noexcept
    {
        for (size_t i = 0U; i < kMaxFileLocks; ++i) {
            FileLock& lock = m_locks[i];
            if (lock.used && (lock.pid == pid)) {
                lock.used = false;
                lock      = FileLock {};
                if (m_activeCount > 0U)
                    --m_activeCount;
            }
        }
    }

    /// @brief Check whether `pid` currently owns any active advisory record lock.
    /// @param pid Process identifier to test.
    /// @return True when `pid` holds at least one active lock, or false otherwise.
    bool hasLocksForProcess(int32_t pid) const noexcept
    {
        if (m_activeCount == 0U)
            return false;
        for (size_t i = 0U; i < kMaxFileLocks; ++i) {
            if (m_locks[i].used && (m_locks[i].pid == pid))
                return true;
        }
        return false;
    }

    /// @brief Count active locks in the table (test and diagnostics helper).
    /// @return Number of used lock slots.
    size_t activeCount() const noexcept
    {
        return m_activeCount;
    }

private:
    /// @brief Sentinel exclusive end for open-ended (through end of file) ranges.
    static constexpr int64_t kRangeInf = 0x7FFFFFFFFFFFFF00LL;

    /// @brief Count of currently active slots inside `m_locks`.
    size_t m_activeCount { 0U };

    /// @brief Fixed pool of advisory lock records.
    FileLock m_locks[kMaxFileLocks] {};
};

} // namespace victorios::sys
