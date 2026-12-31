#pragma once

#include "victorios/sys/AppManifest.hpp"
#include "victorios/sys/PledgePolicy.hpp"
#include "victorios/sys/SecurityPosture.hpp"

#include <stddef.h>
#include <stdint.h>

/// @brief Compilation of parsed application manifests into monotonic spawn-time confinement bundles.
namespace victorios::sys {

/// @brief Monotonic confinement ceilings applied before entering `main()`.
/// @satisfies VICTORIOS-MAC-003-01
struct ConfinementBundle {
    /// @brief Narrowed `pledge` promise state and capability-rights ceiling.
    PledgeState pledge {};
    /// @brief Number of `unveil` subtree rules declared by the manifest.
    uint32_t unveilRuleCount { 0U };
    /// @brief Number of socket capability rules declared by the manifest.
    uint32_t socketRuleCount { 0U };
    /// @brief True when enforcement locks immediately before user entry.
    bool lockOnStart { false };
};

/// @brief Compile `manifest` and `posture` into a bounded `ConfinementBundle`.
/// @param manifest Parsed application manifest.
/// @param posture Active deployment posture policy.
/// @param out Output confinement bundle.
/// @return True when manifest bounds are valid and confinement compiled cleanly.
/// @satisfies VICTORIOS-MAC-003-01
constexpr bool compileManifestConfinement(
    const AppManifest& manifest, const PosturePolicy& posture, ConfinementBundle& out) noexcept
{
    if ((manifest.version != 1U) || (manifest.unveilCount > kMaxManifestUnveils)
        || (manifest.socketCount > kMaxManifestSockets)) {
        return false;
    }
    out.pledge.allowedMask      = static_cast<uint32_t>(PledgePromise::All);
    out.pledge.capRightsCeiling = 0xFFFFFFFFU;
    out.pledge.locked           = false;
    out.unveilRuleCount         = static_cast<uint32_t>(manifest.unveilCount);
    out.socketRuleCount         = static_cast<uint32_t>(manifest.socketCount);

    out.lockOnStart = posture.requireSignedExec || (posture.firewallMode != FirewallDefaultMode::Permissive);
    if (!narrowPledge(out.pledge, manifest.pledgeMask)) {
        return false;
    }
    out.pledge.locked = out.lockOnStart;
    return true;
}

/// @brief Verify that `child` confinement never exceeds `parent` authority.
/// @param parent Enclosing parent confinement bundle.
/// @param child Candidate spawned child confinement bundle.
/// @return True when child promise bits, capability rights, and lock state attenuate monotonically.
/// @satisfies VICTORIOS-MAC-003-01
constexpr bool verifyConfinementAttenuates(const ConfinementBundle& parent, const ConfinementBundle& child) noexcept
{
    if ((child.pledge.allowedMask & ~parent.pledge.allowedMask) != 0U) {
        return false;
    }
    if ((child.pledge.capRightsCeiling & ~parent.pledge.capRightsCeiling) != 0U) {
        return false;
    }
    if (parent.lockOnStart && !child.lockOnStart) {
        return false;
    }
    return true;
}

} // namespace victorios::sys
