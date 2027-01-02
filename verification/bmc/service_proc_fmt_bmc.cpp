#include "victorios/sys/ServiceProcFmt.hpp"

#include <assert.h>
#include <stdint.h>

extern "C" unsigned int __VERIFIER_nondet_uint();

int main()
{
    victorios::sys::ServiceSupervisor sup;
    sup.reset();
    victorios::ipc::SvcTelemetrySnapshot snap {};
    victorios::sys::ServiceProcFmt::populateSnapshot(sup, snap);
    assert(snap.generationId == 0U);
    assert(snap.serviceCount == 0U);

    snap.generationId       = 1U + (__VERIFIER_nondet_uint() & 3U);
    snap.knownGood          = 1U;
    snap.serviceCount       = 1U;
    snap.rows[0].name[0]    = 'p';
    snap.rows[0].name[1]    = '\0';
    snap.rows[0].state      = static_cast<uint8_t>(victorios::sys::ManagedServiceState::Ready);
    snap.rows[0].primaryPid = 10ULL;

    char procBuf[256] {};
    assert(victorios::sys::ServiceProcFmt::formatServicesTable(snap, procBuf, sizeof(procBuf)) > 0U);

    victorios::sys::AuditEpochState audit {};
    uint8_t auditMac[32] {};
    assert(victorios::sys::ServiceProcFmt::sealLifecycleAudit(
        audit, 2U, victorios::sys::ServiceAuditEvent::GenerationCommitted, auditMac));

#ifdef VICTORIOS_BMC_VACUITY_PROBE
#if defined(CPROVER)
    __CPROVER_assert(0, "VANGUARD_VACUITY_PROBE");
#else
    __ESBMC_assert(0, "VANGUARD_VACUITY_PROBE");
#endif
#endif
    return 0;
}
