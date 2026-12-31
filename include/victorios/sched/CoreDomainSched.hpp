#pragma once

#include <stddef.h>
#include <stdint.h>

/// @brief `SMT` security-domain core scheduling preventing cross-sibling secret leaks.
namespace victorios::sched {

/// @brief Security isolation domain assigned to each schedulable thread.
/// @satisfies VICTORIOS-ARCH-002-04
enum class SecurityDomain : uint8_t {
    /// @brief Idle or unallocated sibling slot.
    Idle = 0U,
    /// @brief Trusted Ring-0 or core server context holding secrets.
    TrustedKernel = 1U,
    /// @brief Ring-3 process holding cryptographic keys or credentials.
    SecretHolder = 2U,
    /// @brief Untrusted network or file parser exposed to external bytes.
    UntrustedParser = 3U,
    /// @brief General unprivileged Ring-3 workload without long-lived secrets.
    GeneralUser = 4U
};

/// @brief Active security-domain pair occupying the two `SMT` siblings of one physical core.
/// @satisfies VICTORIOS-ARCH-002-04
struct CorePairState {
    /// @brief Active security domain on sibling thread `0`.
    SecurityDomain sibling0 { SecurityDomain::Idle };
    /// @brief Active security domain on sibling thread `1`.
    SecurityDomain sibling1 { SecurityDomain::Idle };
    /// @brief Monotonic count of co-scheduling attempts rejected by domain policy.
    uint32_t blockedCount { 0U };
};

/// @brief Decide whether two `SecurityDomain` values can safely share one physical `SMT` core.
/// @param lhs Domain on sibling `0`.
/// @param rhs Domain on sibling `1`.
/// @return False when an `UntrustedParser` would share a core with `SecretHolder` or `TrustedKernel`.
/// @satisfies VICTORIOS-ARCH-002-04
constexpr bool canCoSchedule(SecurityDomain lhs, SecurityDomain rhs) noexcept
{
    const bool lhsSecret = (lhs == SecurityDomain::TrustedKernel) || (lhs == SecurityDomain::SecretHolder);
    const bool rhsSecret = (rhs == SecurityDomain::TrustedKernel) || (rhs == SecurityDomain::SecretHolder);
    if (lhsSecret && (rhs == SecurityDomain::UntrustedParser)) {
        return false;
    }
    if (rhsSecret && (lhs == SecurityDomain::UntrustedParser)) {
        return false;
    }
    return true;
}

/// @brief Assign a task domain onto one `SMT` sibling when compatible with its peer.
/// @param pair Mutable physical core-pair state.
/// @param siblingIdx Sibling index (`0` or `1`).
/// @param domain Candidate security domain to schedule.
/// @return True when assigned safely, or false when rejected and counted.
/// @satisfies VICTORIOS-ARCH-002-04
constexpr bool markTaskDomain(CorePairState& pair, uint8_t siblingIdx, SecurityDomain domain) noexcept
{
    if (siblingIdx > 1U) {
        return false;
    }
    const SecurityDomain peer = (siblingIdx == 0U) ? pair.sibling1 : pair.sibling0;
    if (!canCoSchedule(domain, peer)) {
        pair.blockedCount += 1U;
        return false;
    }
    if (siblingIdx == 0U) {
        pair.sibling0 = domain;
    } else {
        pair.sibling1 = domain;
    }
    return true;
}

/// @brief Pick the first candidate task index compatible with the peer `SMT` sibling.
/// @param pair Active physical core-pair state.
/// @param siblingIdx Sibling index (`0` or `1`) selecting the next task.
/// @param candidates Array of candidate task security domains.
/// @param count Number of entries in `candidates`.
/// @return Selected index in `[0, count)`, or `count` when no candidate is safe.
/// @satisfies VICTORIOS-ARCH-002-04
constexpr size_t selectSafeSiblingTask(
    const CorePairState& pair, uint8_t siblingIdx, const SecurityDomain* candidates, size_t count) noexcept
{
    if ((siblingIdx > 1U) || (candidates == nullptr)) {
        return count;
    }
    const SecurityDomain peer = (siblingIdx == 0U) ? pair.sibling1 : pair.sibling0;
    for (size_t i = 0U; i < count; ++i) {
        if (canCoSchedule(candidates[i], peer)) {
            return i;
        }
    }
    return count;
}

} // namespace victorios::sched
