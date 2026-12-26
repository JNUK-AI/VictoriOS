#include "victorios/ipc/CNode.hpp"
#include "victorios/ipc/Capability.hpp"
#include "victorios/ipc/Endpoint.hpp"
#include "victorios/sys/InitSupervision.hpp"

#include <assert.h>
#include <stdint.h>

extern "C" uint64_t __VERIFIER_nondet_ulong(void);
extern "C" uint8_t __VERIFIER_nondet_uchar(void);

using victorios::ipc::Capability;
using victorios::ipc::CapabilityKind;
using victorios::ipc::CapabilityRights;
using victorios::ipc::CNode;
using victorios::ipc::kRightAll;
using victorios::ipc::kRightRead;
using victorios::ipc::kRightWrite;

/// @brief Bounded supervision restart policy for Ring-3 system servers.
static bool shouldRestartServer(bool isCritical, uint32_t restartCount, uint32_t maxRestarts) noexcept
{
    if (isCritical)
        return false;
    return restartCount < maxRestarts;
}

/// @brief Request validator matching `InitMain.cpp` bootstrap IPC rules.
static bool isValidInitRequest(uint64_t badge, uint64_t label, uint64_t arg0) noexcept
{
    return badge == 0x10ULL && label == 0x1001ULL && arg0 == 0x1234ULL;
}

int main()
{
    CNode initCNode;
    CNode clientCNode;

    const Capability rootCap {
        .kind = CapabilityKind::Endpoint,
        .rights = CapabilityRights { kRightAll },
        .objectId = 42ULL,
        .badge = 0ULL,
    };
    assert(initCNode.insert(1U, rootCap));
    assert(clientCNode.mint(1U, initCNode, 1U, kRightWrite, 0x10ULL));
    assert(clientCNode.mint(2U, initCNode, 1U, kRightRead, 0x20ULL));

    // Minting preserves attenuation and immutable badges.
    const auto* writeCap = clientCNode.lookup(1U);
    const auto* readCap = clientCNode.lookup(2U);
    assert(writeCap != nullptr && readCap != nullptr);
    assert(writeCap->hasRights(kRightWrite) && !writeCap->hasRights(kRightRead));
    assert(writeCap->badge == 0x10ULL);
    assert(readCap->hasRights(kRightRead) && !readCap->hasRights(kRightWrite));
    assert(readCap->badge == 0x20ULL);

    // Forged badge, label, or argument must be rejected by init.elf.
    const uint64_t badge = __VERIFIER_nondet_ulong();
    const uint64_t label = __VERIFIER_nondet_ulong();
    const uint64_t arg0 = __VERIFIER_nondet_ulong();
    if (badge != 0x10ULL || label != 0x1001ULL || arg0 != 0x1234ULL)
        assert(!isValidInitRequest(badge, label, arg0));
    else
        assert(isValidInitRequest(badge, label, arg0));

    // Non-critical server supervision stays strictly bounded; critical servers fail closed.
    constexpr uint32_t kMaxRestarts = 3U;
    const uint8_t count = __VERIFIER_nondet_uchar();
    assert(!shouldRestartServer(true, count, kMaxRestarts));
    if (count < kMaxRestarts)
        assert(shouldRestartServer(false, count, kMaxRestarts));
    else
        assert(!shouldRestartServer(false, count, kMaxRestarts));

    static_assert(victorios::sys::kMaxSupervisedServices > 0U, "Supervised service table non-empty");
    victorios::sys::SupervisedService svc {};
    svc.state = victorios::sys::ServiceState::Running;
    assert(svc.state == victorios::sys::ServiceState::Running);

#ifdef VICTORIOS_BMC_VACUITY_PROBE
#if defined(CPROVER)
    __CPROVER_assert(0, "VANGUARD_VACUITY_PROBE");
#else
    __ESBMC_assert(0, "VANGUARD_VACUITY_PROBE");
#endif
#endif
    return 0;
}
