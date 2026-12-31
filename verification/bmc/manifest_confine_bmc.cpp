#include "victorios/sys/ManifestConfine.hpp"

#include <assert.h>
#include <stdint.h>

extern "C" unsigned int __VERIFIER_nondet_uint();

int main()
{
    victorios::sys::AppManifest manifest {};
    manifest.version    = 1U;
    manifest.pledgeMask = __VERIFIER_nondet_uint();
    const victorios::sys::PosturePolicy posture
        = victorios::sys::SecurityPostureParser::resolvePolicy(victorios::sys::PostureId::InternetService);
    victorios::sys::ConfinementBundle parent {};
    assert(victorios::sys::compileManifestConfinement(manifest, posture, parent));
    assert(parent.lockOnStart);

    victorios::sys::ConfinementBundle child {};
    child.pledge.allowedMask      = parent.pledge.allowedMask & 0x01U;
    child.pledge.capRightsCeiling = parent.pledge.capRightsCeiling;
    child.pledge.locked           = parent.pledge.locked;
    child.lockOnStart             = parent.lockOnStart;
    assert(victorios::sys::verifyConfinementAttenuates(parent, child));
    child.lockOnStart = false;
    assert(!victorios::sys::verifyConfinementAttenuates(parent, child));

#ifdef VICTORIOS_BMC_VACUITY_PROBE
#if defined(CPROVER)
    __CPROVER_assert(0, "VANGUARD_VACUITY_PROBE");
#else
    __ESBMC_assert(0, "VANGUARD_VACUITY_PROBE");
#endif
#endif
    return 0;
}
