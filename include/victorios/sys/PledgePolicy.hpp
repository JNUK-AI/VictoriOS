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

/// @brief Return true when `num` belongs to the synchronous `IPC` syscall group.
/// @param num System call number.
/// @return True for `IPC` send, receive, call, or reply operations.
/// @satisfies VICTORIOS-MAC-001-01
constexpr bool isIpcSyscall(victorios::abi::SyscallNumber num) noexcept
{
    const uint64_t id = static_cast<uint64_t>(num);
    return ((id >= 5ULL) && (id <= 8ULL)) || ((id >= 58ULL) && (id <= 60ULL));
}

/// @brief Return true when `num` requires no `pledge` promise bit.
/// @param num System call number.
/// @return True for `Yield`, `GetTid`, `Exit`, and `ThreadExit`.
/// @satisfies VICTORIOS-MAC-001-01
constexpr bool isAlwaysAllowedId(uint64_t num) noexcept
{
    return (num == 2ULL) || (num == 3ULL) || (num == 4ULL) || (num == 35ULL);
}

/// @brief Map a system call number to its required `PledgePromise` bit.
/// @param num System call number.
/// @return Required promise bit, or `0` for always-allowed exit/query calls.
/// @satisfies VICTORIOS-MAC-001-01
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
    if ((id == 19ULL) || (id == 38ULL)) {
        return static_cast<uint32_t>(PledgePromise::Clock);
    }
    const bool isExec = (id == 12ULL) || (id == 16ULL) || (id == 17ULL);
    return isExec ? static_cast<uint32_t>(PledgePromise::Exec) : static_cast<uint32_t>(PledgePromise::Compute);
}

/// @brief Decide whether `state` permits invoking system call `num`.
/// @param state Active thread pledge state.
/// @param num System call number requested.
/// @return True when unlocked or the required promise bit is present.
/// @satisfies VICTORIOS-MAC-001-01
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
