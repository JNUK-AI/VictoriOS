#include "victorios/sys/ServiceGraph.hpp"
#include "victorios/sys/ServiceSupervisor.hpp"

#include <assert.h>
#include <stdint.h>

extern "C" unsigned int __VERIFIER_nondet_uint();

#define SVC_BMC_CHECK(cond)                                                                                            \
    do {                                                                                                               \
        if (!(cond)) {                                                                                                 \
            assert(0);                                                                                                 \
            return 1;                                                                                                  \
        }                                                                                                              \
    } while (0)

int main()
{
    victorios::sys::ServiceManifest prov {};
    prov.manifestVersion     = 2U;
    prov.base.version        = 1U;
    prov.base.name[0]        = 'p';
    prov.base.name[1]        = '\0';
    prov.base.pledgeMask     = 1U;
    prov.binaryPath[0]       = '/';
    prov.binaryPath[1]       = 'b';
    prov.binaryPath[2]       = '\0';
    prov.supervisorName[0]   = 'r';
    prov.supervisorName[1]   = 'o';
    prov.supervisorName[2]   = 'o';
    prov.supervisorName[3]   = 't';
    prov.supervisorName[4]   = '\0';
    prov.tier                = victorios::sys::ServiceTier::Standby;
    prov.criticality         = victorios::sys::ServiceCriticality::Critical;
    prov.readinessMode       = victorios::sys::ServiceReadinessMode::NotifyFd;
    prov.maxRestarts         = 1U;
    prov.provideCount        = 1U;
    prov.provides[0].kind    = victorios::sys::ServiceCapKind::IpcEndpoint;
    prov.provides[0].name[0] = 'e';
    prov.provides[0].name[1] = '\0';

    victorios::sys::ServiceManifest cons {};
    cons.manifestVersion         = 2U;
    cons.base.version            = 1U;
    cons.base.name[0]            = 'c';
    cons.base.name[1]            = '\0';
    cons.base.pledgeMask         = 1U;
    cons.binaryPath[0]           = '/';
    cons.binaryPath[1]           = 'c';
    cons.binaryPath[2]           = '\0';
    cons.supervisorName[0]       = 'p';
    cons.supervisorName[1]       = '\0';
    cons.readinessMode           = victorios::sys::ServiceReadinessMode::Immediate;
    cons.requireCount            = 1U;
    cons.requiredCaps[0].kind    = victorios::sys::ServiceCapKind::IpcEndpoint;
    cons.requiredCaps[0].name[0] = 'e';
    cons.requiredCaps[0].name[1] = '\0';

    victorios::sys::ConfinementBundle conf {};
    conf.pledge.allowedMask = 1U;
    conf.pledge.locked      = true;
    conf.lockOnStart        = true;

    victorios::sys::ServiceGraph graph;
    graph.reset();
    SVC_BMC_CHECK(graph.addService(cons, conf) == victorios::sys::ServiceGraphError::Ok);
    SVC_BMC_CHECK(graph.addService(prov, conf) == victorios::sys::ServiceGraphError::Ok);
    SVC_BMC_CHECK(graph.validateAndResolve() == victorios::sys::ServiceGraphError::Ok);
    SVC_BMC_CHECK(graph.startOrderAt(0U) == 1U);
    SVC_BMC_CHECK(graph.startOrderAt(1U) == 0U);
    SVC_BMC_CHECK(graph.shutdownOrderAt(0U) == 0U);
    SVC_BMC_CHECK(graph.shutdownOrderAt(1U) == 1U);

    victorios::sys::ServiceSupervisor sup;
    sup.reset();
    constexpr uint32_t gen1 = 1U;
    uint8_t genDigest[32] {};
    SVC_BMC_CHECK(sup.commitGeneration(graph, gen1, genDigest));
    SVC_BMC_CHECK(sup.requestStart(1U, 10ULL, 1ULL));
    SVC_BMC_CHECK(sup.registerStandbyReplica(1U, 11ULL));
    SVC_BMC_CHECK(sup.markReady(1U));
    SVC_BMC_CHECK(sup.markActiveGenerationGood());
    SVC_BMC_CHECK(sup.requestStart(0U, 20ULL, 2ULL));

    victorios::sys::SupervisorActionKind act = victorios::sys::SupervisorActionKind::None;
    SVC_BMC_CHECK(sup.recordExit(1U, 1LL, 5ULL, 100ULL, act));
    SVC_BMC_CHECK(act == victorios::sys::SupervisorActionKind::CutoverStandby);

    SVC_BMC_CHECK(sup.beginDraining(0U, 10ULL, 5ULL));
    bool forceKill = false;
    SVC_BMC_CHECK(sup.completeDrain(0U, 16ULL, false, forceKill));
    SVC_BMC_CHECK(forceKill);
    SVC_BMC_CHECK(sup.requestRestart(0U, 17ULL));
    const uint64_t symTick = 17ULL + static_cast<uint64_t>(__VERIFIER_nondet_uint() & 15U);
    SVC_BMC_CHECK(sup.canRestartNow(0U, symTick));

    SVC_BMC_CHECK(!sup.rollbackGeneration());
    SVC_BMC_CHECK(sup.emergencyShellRequired());

#ifdef VICTORIOS_BMC_VACUITY_PROBE
#if defined(CPROVER)
    __CPROVER_assert(0, "VANGUARD_VACUITY_PROBE");
#else
    __ESBMC_assert(0, "VANGUARD_VACUITY_PROBE");
#endif
#endif
    return 0;
}
