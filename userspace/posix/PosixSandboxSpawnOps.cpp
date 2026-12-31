#include "victorios/abi/Syscall.hpp"
#include "victorios/net/SocketCapPolicy.hpp"
#include "victorios/sys/ManifestConfine.hpp"

#include <stddef.h>
#include <stdint.h>

namespace victorios::posix {

/// @brief Translate manifest socket rules into a locked `SocketCapTable` for a spawned child.
/// @param manifest Parsed application manifest.
/// @param lockTable True to lock the table immediately before user `main`.
/// @param outTable Destination socket capability table.
/// @return True when all rules compiled cleanly.
/// @satisfies VICTORIOS-MAC-003-03
bool pushChildSocketCaps(
    const victorios::sys::AppManifest& manifest, bool lockTable, victorios::net::SocketCapTable& outTable) noexcept
{
    outTable = victorios::net::SocketCapTable {};
    for (size_t i = 0U; i < manifest.socketCount; ++i) {
        const victorios::sys::ManifestSocketRule& src = manifest.sockets[i];
        victorios::net::SocketCapRule dst {};
        dst.protocol     = src.protocol;
        dst.direction    = static_cast<victorios::net::SocketDir>(src.direction);
        dst.port         = src.port;
        dst.loopbackOnly = src.loopbackOnly;
        if (!victorios::net::addSocketCapRule(outTable, dst)) {
            return false;
        }
    }
    if (lockTable) {
        victorios::net::lockSocketCapTable(outTable);
    }
    return true;
}

/// @brief Compile and lock `pledge`, `unveil`, and socket ceilings for a spawned child process.
/// @param manifest Parsed application manifest.
/// @param posture Active deployment posture policy.
/// @param outBundle Output compiled confinement bundle.
/// @param outSockets Output socket capability table.
/// @return True when confinement locked cleanly.
/// @satisfies VICTORIOS-MAC-003-03
bool lockChildPledgeAndUnveil(const victorios::sys::AppManifest& manifest, const victorios::sys::PosturePolicy& posture,
    victorios::sys::ConfinementBundle& outBundle, victorios::net::SocketCapTable& outSockets) noexcept
{
    if (!victorios::sys::compileManifestConfinement(manifest, posture, outBundle)) {
        return false;
    }
    return pushChildSocketCaps(manifest, outBundle.lockOnStart, outSockets);
}

/// @brief Apply manifest confinement ceilings on `posix_spawn` before entering user `main`.
/// @param manifest Parsed application manifest.
/// @param parentBundle Enclosing parent confinement bundle (nullable for init).
/// @return Zero on success, or `kErrPerm` on escalation attempt.
/// @satisfies VICTORIOS-MAC-003-03
int64_t applyManifestOnSpawn(
    const victorios::sys::AppManifest& manifest, const victorios::sys::ConfinementBundle* parentBundle) noexcept
{
    const victorios::sys::PosturePolicy posture = victorios::sys::SecurityPostureParser::compileTimePolicy();
    victorios::sys::ConfinementBundle childBundle {};
    victorios::net::SocketCapTable childSockets {};
    if (!lockChildPledgeAndUnveil(manifest, posture, childBundle, childSockets)) {
        return victorios::abi::kErrInvalidArg;
    }
    if ((parentBundle != nullptr) && !victorios::sys::verifyConfinementAttenuates(*parentBundle, childBundle)) {
        return victorios::abi::kErrPerm;
    }
    return 0LL;
}

} // namespace victorios::posix
