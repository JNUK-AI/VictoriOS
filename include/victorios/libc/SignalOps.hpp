/// @file SignalOps.hpp
/// @brief Freestanding signal-delivery tracking shared between `Signal.cpp` and blocking calls.
#pragma once

#include <stddef.h>
#include <stdint.h>

/// @brief Freestanding signal-delivery tracking shared by `Signal.cpp` and blocking calls.
namespace victorios::libc {

/// @brief Bitmask of signals delivered to this process; updated by the signal trampoline.
extern volatile uint64_t sigDeliveredMask;

/// @brief Per-signal delivery counters `[1, 64]`; incremented by the signal trampoline.
extern volatile uint64_t sigDeliveredCounts[65];

/// @brief Compare delivery counters and report a needed `EINTR` return.
/// @param seen In/out array of 65 per-signal delivery counts already observed.
/// @return True when a newly delivered signal was installed without `SA_RESTART`.
/// @note Unlike the cumulative `sigDeliveredMask`, counters detect repeated
/// deliveries of the same signal.
bool sigConsumeEintrCounts(uint64_t* seen) noexcept;

/// @brief Inspect freshly delivered signals and report a needed `EINTR` return.
/// @param seen In/out cumulative mask of already-observed deliveries.
/// @return True when a newly delivered signal was installed without `SA_RESTART`.
bool sigCheckEintr(uint64_t& seen) noexcept;

/// @brief Like `sigCheckEintr`, but consumes the observed delivery bits.
/// @param seen In/out cumulative mask of already-observed deliveries.
/// @return True when a newly delivered non-`SA_RESTART` signal was observed.
/// @note `sigDeliveredMask` is cumulative; consuming the bits makes repeated
/// deliveries of the same signal observable again by later waiters.
bool sigConsumeEintr(uint64_t& seen) noexcept;

/// @brief Maximum buffer capacity needed by `sig2strCore` (`SIG2STR_MAX`).
inline constexpr size_t kSig2StrMax = 32U;

/// @brief Entry mapping a POSIX signal number to its short name without `"SIG"`.
/// @satisfies POSIX-2024-SIG-001-01
struct SignalNameEntry {
    /// @brief Numeric POSIX signal identifier.
    int number;
    /// @brief Null-terminated signal name without `"SIG"` prefix.
    const char* name;
};

/// @brief Table of standard `POSIX.1-2024` signal names.
inline constexpr SignalNameEntry kSignalNames[] = {
    { 1, "HUP" },
    { 2, "INT" },
    { 3, "QUIT" },
    { 4, "ILL" },
    { 5, "TRAP" },
    { 6, "ABRT" },
    { 7, "BUS" },
    { 8, "FPE" },
    { 9, "KILL" },
    { 10, "USR1" },
    { 11, "SEGV" },
    { 12, "USR2" },
    { 13, "PIPE" },
    { 14, "ALRM" },
    { 15, "TERM" },
    { 17, "CHLD" },
    { 18, "CONT" },
    { 19, "STOP" },
    { 20, "TSTP" },
    { 21, "TTIN" },
    { 22, "TTOU" },
    { 23, "URG" },
    { 24, "XCPU" },
    { 25, "XFSZ" },
    { 26, "VTALRM" },
    { 27, "PROF" },
    { 28, "WINCH" },
    { 29, "IO" },
    { 31, "SYS" },
};

/// @brief Number of entries in `kSignalNames`.
inline constexpr size_t kSignalNameCount = sizeof(kSignalNames) / sizeof(kSignalNames[0]);

/// @brief Format POSIX signal `signum` into `outBuf` without the `"SIG"` prefix.
/// @param signum Signal number to format.
/// @param outBuf Destination character buffer.
/// @param outCap Capacity of `outBuf` in bytes.
/// @return Zero on success, or `-1` on invalid signal or undersized buffer.
/// @satisfies POSIX-2024-SIG-001-01
constexpr int sig2strCore(int signum, char* outBuf, size_t outCap) noexcept
{
    if ((outBuf == nullptr) || (outCap == 0U))
        return -1;
    for (size_t idx = 0U; idx < kSignalNameCount; ++idx) {
        if (kSignalNames[idx].number == signum) {
            const char* src = kSignalNames[idx].name;
            size_t i        = 0U;
            while (src[i] != '\0') {
                if (i + 1U >= outCap)
                    return -1;
                outBuf[i] = src[i];
                ++i;
            }
            outBuf[i] = '\0';
            return 0;
        }
    }
    return -1;
}

/// @brief Parse signal name `name` (without `"SIG"` prefix) into `outSignum`.
/// @param name Null-terminated signal name string.
/// @param outSignum Output receiving the resolved signal number.
/// @return Zero on success, or `-1` when `name` is null or unknown.
/// @satisfies POSIX-2024-SIG-001-01
constexpr int str2sigCore(const char* name, int& outSignum) noexcept
{
    if ((name == nullptr) || (name[0] == '\0'))
        return -1;
    for (size_t idx = 0U; idx < kSignalNameCount; ++idx) {
        const char* cand = kSignalNames[idx].name;
        size_t i         = 0U;
        while ((cand[i] != '\0') && (name[i] == cand[i]))
            ++i;
        if ((cand[i] == '\0') && (name[i] == '\0')) {
            outSignum = kSignalNames[idx].number;
            return 0;
        }
    }
    return -1;
}

} // namespace victorios::libc
