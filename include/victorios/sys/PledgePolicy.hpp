#pragma once

#include "victorios/abi/Syscall.hpp"

#include <stddef.h>
#include <stdint.h>

/// @brief Irrevocable `pledge` promise bitmasks and monotonic capability-rights ceilings.
namespace victorios::sys {

/// @brief Promise bitmask flags controlling permitted system-call categories.
/// @satisfies VICTORIOS-MAC-001-01
enum class PledgePromise : uint32_t {
    /// @brief Standard console and self-exit operations.
    Stdio = 1U << 0U,
    /// @brief Pure memory computation and thread yield operations.
    Compute = 1U << 1U,
    /// @brief Loopback socket operations.
    Loopback = 1U << 2U,
    /// @brief Outbound network client operations.
    NetClient = 1U << 3U,
    /// @brief Inbound network listener operations.
    NetServer = 1U << 4U,
    /// @brief Read-only filesystem operations.
    FsRead = 1U << 5U,
    /// @brief Writable filesystem operations.
    FsWrite = 1U << 6U,
    /// @brief Process spawn and `execve` operations.
    Exec = 1U << 7U,
    /// @brief Synchronous `IPC` operations.
    Ipc = 1U << 8U,
    /// @brief Clock and timer queries.
    Clock = 1U << 9U,
    /// @brief Full unrestricted baseline promise set.
    All = 0x3FFU
};

/// @brief Per-thread irrevocable `pledge` state and capability-rights ceiling.
/// @satisfies VICTORIOS-MAC-001-01
struct PledgeState {
    /// @brief Bitwise disjunction of active `PledgePromise` groups.
    uint32_t allowedMask { static_cast<uint32_t>(PledgePromise::All) };
    /// @brief Maximum transferable capability-rights bitmask.
    uint32_t capRightsCeiling { 0xFFFFFFFFU };
    /// @brief True once `narrowPledge` has locked this state against widening.
    bool locked { false };
};

/// @brief Monotonically narrow `state.allowedMask` by intersecting with `requestedMask`.
/// @param state Mutable per-thread pledge state.
/// @param requestedMask Requested promise mask; widening bits are always rejected.
/// @return True on narrowing success, or false on widening attempt.
/// @satisfies VICTORIOS-MAC-001-01
constexpr bool narrowPledge(PledgeState& state, uint32_t requestedMask) noexcept
{
    const uint32_t allBits = static_cast<uint32_t>(PledgePromise::All);
    const uint32_t masked  = requestedMask & allBits;
    if (state.locked && ((masked & ~state.allowedMask) != 0U)) {
        return false;
    }
    state.allowedMask &= masked;
    state.locked = true;
    return true;
}

/// @brief Monotonically attenuate `state.capRightsCeiling` by intersecting with `newCeiling`.
/// @param state Mutable per-thread pledge state.
/// @param newCeiling Candidate rights ceiling; widening attempts fail closed.
/// @return True when attenuated without widening.
/// @satisfies VICTORIOS-MAC-001-01
constexpr bool attenuateCapCeiling(PledgeState& state, uint32_t newCeiling) noexcept
{
    if (state.locked && ((newCeiling & ~state.capRightsCeiling) != 0U)) {
        return false;
    }
    state.capRightsCeiling &= newCeiling;
    return true;
}

/// @brief Sentinel `arg1` leaving `capRightsCeiling` unchanged while allowing explicit zero ceiling.
/// @satisfies VICTORIOS-MAC-001-03
inline constexpr uint64_t kPledgeKeepCapCeiling = UINT64_MAX;

/// @brief Deny bit returned for privileged or unknown system calls when a thread is locked.
/// @satisfies VICTORIOS-MAC-001-03
inline constexpr uint32_t kPledgeDenyLocked = 0x80000000U;

/// @brief Return true when `num` belongs to the synchronous `IPC` or capability syscall group.
/// @param num System call number.
/// @return True for `IPC`, capability, or shared-memory operations.
/// @satisfies VICTORIOS-MAC-001-03
constexpr bool isIpcSyscall(victorios::abi::SyscallNumber num) noexcept
{
    const uint64_t id = static_cast<uint64_t>(num);
    return ((id >= 5ULL) && (id <= 11ULL)) || (id == 22ULL) || (id == 42ULL) || ((id >= 56ULL) && (id <= 60ULL));
}

/// @brief Return true when `num` requires no `pledge` promise bit.
/// @param num System call number.
/// @return True for `Yield`, `GetTid`, `Exit`, `SigReturn`, `ThreadExit`, and `Pledge`.
/// @satisfies VICTORIOS-MAC-001-03
constexpr bool isAlwaysAllowedId(uint64_t num) noexcept
{
    return (num == 2ULL) || (num == 3ULL) || (num == 4ULL) || (num == 27ULL) || (num == 35ULL) || (num == 64ULL);
}

/// @brief Return true when `id` belongs to the clock or timer syscall category.
/// @param id Raw system call identifier.
/// @return True for `GetTicks`, `SetItimer`, `GetItimer`, or `WallClock`.
/// @satisfies VICTORIOS-MAC-001-03
constexpr bool isClockSyscallId(uint64_t id) noexcept
{
    return (id == 19ULL) || (id == 33ULL) || (id == 34ULL) || (id == 38ULL);
}

/// @brief Return true when `id` spawns, executes, signals, or adjusts scheduling of processes.
/// @param id Raw system call identifier.
/// @return True for `ProcSpawn`, `ForkProcess`, `ExecImage`, `WaitTid`, `KillTid`, `SigQueue`, or `SchedSetPolicy`.
/// @satisfies VICTORIOS-MAC-001-03
constexpr bool isExecSyscallId(uint64_t id) noexcept
{
    return (id == 12ULL) || (id == 16ULL) || (id == 17ULL) || (id == 18ULL) || (id == 21ULL) || (id == 32ULL)
        || (id == 44ULL);
}

/// @brief Return true when `id` performs pure memory, futex, self-signal, or entropy computation.
/// @param id Raw system call identifier.
/// @return True when permitted under `PledgePromise::Compute`.
/// @satisfies VICTORIOS-MAC-001-03
constexpr bool isComputeSyscallId(uint64_t id) noexcept
{
    return ((id >= 13ULL) && (id <= 15ULL)) || (id == 23ULL) || (id == 24ULL) || (id == 25ULL) || (id == 26ULL)
        || ((id >= 28ULL) && (id <= 31ULL)) || (id == 41ULL) || (id == 45ULL) || ((id >= 50ULL) && (id <= 55ULL));
}

/// @brief Map a system call number to its required `PledgePromise` bit.
/// @param num System call number.
/// @return Required promise bit, `0` for always-allowed calls, or `kPledgeDenyLocked` for privileged/unknown calls.
/// @satisfies VICTORIOS-MAC-001-03
constexpr uint32_t requiredPromiseForSyscall(victorios::abi::SyscallNumber num) noexcept
{
    const uint64_t id = static_cast<uint64_t>(num);
    if (isAlwaysAllowedId(id)) {
        return 0U;
    }
    if (isIpcSyscall(num)) {
        return static_cast<uint32_t>(PledgePromise::Ipc);
    }
    if ((id == 1ULL) || (id == 20ULL)) {
        return static_cast<uint32_t>(PledgePromise::Stdio);
    }
    if (isClockSyscallId(id)) {
        return static_cast<uint32_t>(PledgePromise::Clock);
    }
    if (isExecSyscallId(id)) {
        return static_cast<uint32_t>(PledgePromise::Exec);
    }
    if (isComputeSyscallId(id)) {
        return static_cast<uint32_t>(PledgePromise::Compute);
    }
    return kPledgeDenyLocked;
}

/// @brief Decide whether `state` permits invoking system call `num`.
/// @param state Active thread pledge state.
/// @param num System call number requested.
/// @return True when unlocked or the required promise bit is present.
/// @satisfies VICTORIOS-MAC-001-03
constexpr bool isSyscallAllowed(const PledgeState& state, victorios::abi::SyscallNumber num) noexcept
{
    if (!state.locked) {
        return true;
    }
    const uint32_t req = requiredPromiseForSyscall(num);
    if (req == 0U) {
        return true;
    }
    return (state.allowedMask & req) != 0U;
}

} // namespace victorios::sys
