#pragma once

#include <stddef.h>
#include <stdint.h>

/// @brief Read-only kernel `vDSO` clock page ABI shared with freestanding `libc`.
namespace victorios::abi {

/// @brief Magic signature identifying a valid `VdsoClockData` page (`"VICVDSO1"`).
inline constexpr uint64_t kVdsoMagic = 0x5649435644534F31ULL;

/// @brief Structure layout version number for `VdsoClockData`.
inline constexpr uint32_t kVdsoVersion = 1U;

/// @brief Maximum bounded retry iterations for a lock-free seqlock read.
inline constexpr uint32_t kVdsoMaxReadRetries = 64U;

/// @brief Nanoseconds per second used for `timespec` conversion.
inline constexpr uint64_t kVdsoNsPerSecond = 1000000000ULL;

/// @brief Cache-line-aligned clock snapshot published read-only into every Ring-3 address space.
/// @satisfies VICTORIOS-MK-VDSO
struct alignas(64) VdsoClockData {
    /// @brief Magic signature equal to `kVdsoMagic`.
    uint64_t magic { 0ULL };
    /// @brief ABI version equal to `kVdsoVersion`.
    uint32_t version { 0U };
    /// @brief Seqlock generation counter (odd while the kernel updates fields).
    uint32_t seq { 0U };
    /// @brief Monotonic kernel timer ticks accumulated since boot.
    uint64_t timerTicks { 0ULL };
    /// @brief Kernel timer tick frequency in Hz.
    uint64_t timerHz { 0ULL };
    /// @brief Wall-clock base seconds at `wallTickBase`.
    int64_t wallSecBase { 0LL };
    /// @brief Wall-clock base nanoseconds at `wallTickBase` (`0..999999999`).
    int64_t wallNsecBase { 0LL };
    /// @brief Monotonic tick snapshot matching `wallSecBase` and `wallNsecBase`.
    uint64_t wallTickBase { 0ULL };
    /// @brief Timestamp counter snapshot captured at the latest tick update.
    uint64_t tickTscSnapshot { 0ULL };
    /// @brief Calibrated timestamp counter frequency in Hz (`0` disables interpolation).
    uint64_t tscFreqHz { 0ULL };
    /// @brief Number of online logical `CPU` cores visible to system servers.
    uint32_t onlineCpus { 1U };
    /// @brief Reserved padding preserving alignment for future read-only fields.
    uint32_t reserved { 0U };
};

static_assert(sizeof(VdsoClockData) == 128U, "VdsoClockData ABI size must stay 128 bytes");
static_assert(offsetof(VdsoClockData, seq) == 12U, "VdsoClockData::seq offset mismatch");
static_assert(offsetof(VdsoClockData, timerTicks) == 16U, "VdsoClockData::timerTicks offset mismatch");
static_assert(offsetof(VdsoClockData, timerHz) == 24U, "VdsoClockData::timerHz offset mismatch");
static_assert(offsetof(VdsoClockData, wallSecBase) == 32U, "VdsoClockData::wallSecBase offset mismatch");
static_assert(offsetof(VdsoClockData, wallNsecBase) == 40U, "VdsoClockData::wallNsecBase offset mismatch");
static_assert(offsetof(VdsoClockData, wallTickBase) == 48U, "VdsoClockData::wallTickBase offset mismatch");

/// @brief Torn-read-free local copy of `VdsoClockData` fields returned to callers.
/// @satisfies VICTORIOS-MK-VDSO
struct VdsoSnapshot {
    /// @brief Monotonic kernel timer ticks.
    uint64_t timerTicks { 0ULL };
    /// @brief Kernel timer tick frequency in Hz.
    uint64_t timerHz { 0ULL };
    /// @brief Wall-clock base seconds.
    int64_t wallSecBase { 0LL };
    /// @brief Wall-clock base nanoseconds (`0..999999999`).
    int64_t wallNsecBase { 0LL };
    /// @brief Monotonic tick count matching the wall-clock base.
    uint64_t wallTickBase { 0ULL };
    /// @brief Timestamp counter snapshot at the latest tick.
    uint64_t tickTscSnapshot { 0ULL };
    /// @brief Calibrated timestamp counter frequency in Hz.
    uint64_t tscFreqHz { 0ULL };
    /// @brief Number of online logical `CPU` cores.
    uint32_t onlineCpus { 1U };
};

/// @brief Open a seqlock write window on `page` by advancing `seq` to an odd value.
/// @param page Writable kernel-side alias of the shared `vDSO` page.
/// @satisfies VICTORIOS-MK-VDSO
// misra-cpp23-exempt: MISRA-M23-020 (constexpr-cpp23) - mutates page via atomic builtin
inline void vdsoWriteBegin(VdsoClockData& page) noexcept
{
    const uint32_t cur = __atomic_load_n(&page.seq, __ATOMIC_RELAXED);
    __atomic_store_n(&page.seq, cur + 1U, __ATOMIC_RELAXED);
    __atomic_thread_fence(__ATOMIC_RELEASE);
}

/// @brief Close a seqlock write window on `page` by advancing `seq` to an even value.
/// @param page Writable kernel-side alias of the shared `vDSO` page.
/// @satisfies VICTORIOS-MK-VDSO
// misra-cpp23-exempt: MISRA-M23-020 (constexpr-cpp23) - mutates page via atomic builtin
inline void vdsoWriteEnd(VdsoClockData& page) noexcept
{
    __atomic_thread_fence(__ATOMIC_RELEASE);
    const uint32_t cur = __atomic_load_n(&page.seq, __ATOMIC_RELAXED);
    __atomic_store_n(&page.seq, cur + 1U, __ATOMIC_RELEASE);
}

/// @brief Read a consistent snapshot from the read-only `vDSO` page without syscalls.
/// @param page Pointer to the mapped `VdsoClockData` page.
/// @param out Output snapshot filled on success.
/// @return True when a consistent snapshot was read, or false to fall back to a syscall.
/// @satisfies VICTORIOS-MK-VDSO
inline bool readVdsoSnapshot(const volatile VdsoClockData* page, VdsoSnapshot& out) noexcept
{
    if (page == nullptr)
        return false;
    if ((page->magic != kVdsoMagic) || (page->version != kVdsoVersion))
        return false;

    for (uint32_t attempt = 0U; attempt < kVdsoMaxReadRetries; ++attempt) {
        const uint32_t seq0 = __atomic_load_n(&page->seq, __ATOMIC_ACQUIRE);
        if ((seq0 & 1U) != 0U)
            continue;

        const uint64_t ticks    = page->timerTicks;
        const uint64_t hz       = page->timerHz;
        const int64_t wallSec   = page->wallSecBase;
        const int64_t wallNsec  = page->wallNsecBase;
        const uint64_t wallTick = page->wallTickBase;
        const uint64_t tscSnap  = page->tickTscSnapshot;
        const uint64_t tscHz    = page->tscFreqHz;
        const uint32_t cpus     = page->onlineCpus;

        __atomic_thread_fence(__ATOMIC_ACQUIRE);
        const uint32_t seq1 = __atomic_load_n(&page->seq, __ATOMIC_RELAXED);
        if ((seq0 == seq1) && (hz != 0ULL)) {
            out.timerTicks      = ticks;
            out.timerHz         = hz;
            out.wallSecBase     = wallSec;
            out.wallNsecBase    = wallNsec;
            out.wallTickBase    = wallTick;
            out.tickTscSnapshot = tscSnap;
            out.tscFreqHz       = tscHz;
            out.onlineCpus      = cpus;
            return true;
        }
    }
    return false;
}

/// @brief Convert a `VdsoSnapshot` to monotonic seconds and nanoseconds.
/// @param snap Valid snapshot read from `readVdsoSnapshot()`.
/// @param outSec Output monotonic seconds since boot.
/// @param outNsec Output nanoseconds within the second (`0..999999999`).
/// @return True on success, or false when `timerHz` is zero.
/// @satisfies VICTORIOS-MK-VDSO
inline bool computeMonotonicTimespec(const VdsoSnapshot& snap, int64_t& outSec, int64_t& outNsec) noexcept
{
    if (snap.timerHz == 0ULL)
        return false;
    const uint64_t sec         = snap.timerTicks / snap.timerHz;
    const uint64_t remTicks    = snap.timerTicks % snap.timerHz;
    const uint64_t nsecPerTick = kVdsoNsPerSecond / snap.timerHz;
    const uint64_t nsec        = remTicks * nsecPerTick;
    if ((sec > static_cast<uint64_t>(INT64_MAX)) || (nsec >= kVdsoNsPerSecond))
        return false;
    outSec  = static_cast<int64_t>(sec);
    outNsec = static_cast<int64_t>(nsec);
    return true;
}

/// @brief Convert a `VdsoSnapshot` to `CLOCK_REALTIME` seconds and nanoseconds.
/// @param snap Valid snapshot read from `readVdsoSnapshot()`.
/// @param outSec Output epoch seconds clamped to non-negative values.
/// @param outNsec Output nanoseconds within the second (`0..999999999`).
/// @return True on success, or false when `timerHz` is zero or values overflow.
/// @satisfies VICTORIOS-MK-VDSO
inline bool computeRealtimeTimespec(const VdsoSnapshot& snap, int64_t& outSec, int64_t& outNsec) noexcept
{
    if (snap.timerHz == 0ULL)
        return false;
    const uint64_t elapsedTicks = snap.timerTicks >= snap.wallTickBase ? (snap.timerTicks - snap.wallTickBase) : 0ULL;
    const uint64_t deltaSec     = elapsedTicks / snap.timerHz;
    const uint64_t remTicks     = elapsedTicks % snap.timerHz;
    const uint64_t nsecPerTick  = kVdsoNsPerSecond / snap.timerHz;
    const uint64_t deltaNsec    = remTicks * nsecPerTick;
    if ((deltaSec > static_cast<uint64_t>(INT64_MAX)) || (deltaNsec >= kVdsoNsPerSecond) || (snap.wallNsecBase < 0LL)
        || (static_cast<uint64_t>(snap.wallNsecBase) >= kVdsoNsPerSecond)) {
        return false;
    }
    const int64_t deltaSecSigned = static_cast<int64_t>(deltaSec);
    if (snap.wallSecBase > INT64_MAX - deltaSecSigned)
        return false;
    int64_t sec  = snap.wallSecBase + deltaSecSigned;
    int64_t nsec = snap.wallNsecBase + static_cast<int64_t>(deltaNsec);
    if (nsec >= static_cast<int64_t>(kVdsoNsPerSecond)) {
        if (sec == INT64_MAX)
            return false;
        nsec -= static_cast<int64_t>(kVdsoNsPerSecond);
        sec += 1LL;
    }
    if (sec < 0LL) {
        sec  = 0LL;
        nsec = 0LL;
    }
    outSec  = sec;
    outNsec = nsec;
    return true;
}

} // namespace victorios::abi