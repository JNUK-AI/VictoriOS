#include "victorios/sys/ServiceGenerationLoader.hpp"
#include "victorios/sys/ServiceGraph.hpp"
#include "victorios/sys/ServiceLogRing.hpp"
#include "victorios/sys/ServiceManifestParser.hpp"
#include "victorios/sys/ServiceProcFmt.hpp"
#include "victorios/sys/ServiceSupervisor.hpp"

#include <assert.h>
#include <stdint.h>

extern "C" unsigned int __VERIFIER_nondet_uint();
extern "C" unsigned char __VERIFIER_nondet_uchar();

int main()
{
    // 1. ServiceLogRing bounded write, read, and zeroising reset.
    victorios::sys::ServiceLogRing ring;
    uint8_t sample[8] {};
    for (size_t i = 0U; i < 8U; ++i) {
        sample[i] = __VERIFIER_nondet_uchar();
    }
    assert(ring.write(victorios::types::Span<const uint8_t>(sample, 8U)) == 8U);
    assert(ring.size() == 8U);
    uint8_t readBack[8] {};
    assert(ring.read(readBack, 8U) == 8U);
    assert(readBack[0] == sample[0]);
    ring.reset();
    assert(ring.size() == 0U);

    // 2. ServiceManifestParser, digest verification, and confinement compilation.
    static const char kProvJson[]
        = "{\"name\":\"p\",\"version\":2,\"binary\":\"/bin/p\",\"pledge\":[\"stdio\",\"loopback\"],"
          "\"service\":{\"tier\":\"standby\",\"criticality\":\"critical\",\"readiness_mode\":\"notify_fd\","
          "\"max_restarts\":1,\"provides\":[{\"kind\":\"tcp_socket\",\"name\":\"p.http\",\"port\":8080}]}}";
    static const char kConsJson[] = "{\"name\":\"c\",\"version\":2,\"binary\":\"/bin/c\",\"pledge\":[\"stdio\"],"
                                    "\"service\":{\"supervisor\":\"p\",\"readiness_mode\":\"immediate\","
                                    "\"requires\":[{\"kind\":\"tcp_socket\",\"name\":\"p.http\",\"port\":8080}]}}";

    victorios::sys::ServiceManifest prov {};
    victorios::sys::ServiceManifest cons {};
    assert(victorios::sys::ServiceManifestParser::parse(
               victorios::types::Span<const uint8_t>(
                   static_cast<const uint8_t*>(static_cast<const void*>(kProvJson)), sizeof(kProvJson) - 1U),
               prov)
        == victorios::sys::ServiceManifestError::Ok);
    assert(victorios::sys::ServiceManifestParser::parse(
               victorios::types::Span<const uint8_t>(
                   static_cast<const uint8_t*>(static_cast<const void*>(kConsJson)), sizeof(kConsJson) - 1U),
               cons)
        == victorios::sys::ServiceManifestError::Ok);

    const victorios::sys::PosturePolicy strict
        = victorios::sys::SecurityPostureParser::resolvePolicy(victorios::sys::PostureId::InternetService);
    victorios::sys::ConfinementBundle provConf {};
    victorios::sys::ConfinementBundle consConf {};
    assert(victorios::sys::compileServiceConfinement(prov, strict, provConf));
    assert(victorios::sys::compileServiceConfinement(cons, strict, consConf));

    uint8_t digest[victorios::sys::kServiceDigestBytes] {};
    bool warn = false;
    assert(victorios::sys::verifyServiceBinaryDigest(prov, strict, digest, warn)
        == victorios::sys::ServiceManifestError::DigestRequired);

    // 3. ServiceGraph addService, validateAndResolve, and reset.
    victorios::sys::ServiceGraph graph;
    assert(graph.addService(cons, consConf) == victorios::sys::ServiceGraphError::Ok);
    assert(graph.addService(prov, provConf) == victorios::sys::ServiceGraphError::Ok);
    assert(graph.validateAndResolve() == victorios::sys::ServiceGraphError::Ok);
    assert(graph.startOrderAt(0U) == 1U);
    assert(graph.startOrderAt(1U) == 0U);
    assert(graph.shutdownOrderAt(0U) == 0U);
    assert(graph.shutdownOrderAt(1U) == 1U);

    // 4. ServiceSupervisor commit, standby cutover, drain, rollback, and reset.
    victorios::sys::ServiceSupervisor sup;
    uint8_t genDigest[32] {};
    assert(sup.commitGeneration(graph, 1U, genDigest));
    assert(sup.requestStart(1U, 10ULL, 1ULL));
    assert(sup.registerStandbyReplica(1U, 11ULL));
    assert(sup.markReady(1U));
    assert(sup.markActiveGenerationGood());
    assert(sup.requestStart(0U, 20ULL, 2ULL));

    victorios::sys::SupervisorActionKind act = victorios::sys::SupervisorActionKind::None;
    assert(sup.recordExit(1U, 1LL, 5ULL, 100ULL, act));
    assert(act == victorios::sys::SupervisorActionKind::CutoverStandby);

    assert(sup.beginDraining(0U, 10ULL, 5ULL));
    bool forceKill = false;
    assert(sup.completeDrain(0U, 16ULL, false, forceKill));
    assert(forceKill);
    assert(sup.requestRestart(0U, 17ULL));
    assert(sup.canRestartNow(0U, 17ULL));

    assert(sup.commitGeneration(graph, 2U, genDigest));
    victorios::ipc::SvcTelemetrySnapshot snap {};
    victorios::sys::ServiceProcFmt::populateSnapshot(sup, snap);
    assert(snap.generationId == 2U);
    char procBuf[256] {};
    assert(victorios::sys::ServiceProcFmt::formatServicesTable(snap, procBuf, sizeof(procBuf)) > 0U);
    victorios::sys::AuditEpochState audit {};
    uint8_t auditMac[32] {};
    assert(victorios::sys::ServiceProcFmt::sealLifecycleAudit(
        audit, 2U, victorios::sys::ServiceAuditEvent::GenerationCommitted, auditMac));
    assert(sup.rollbackGeneration());
    assert(sup.activeSnapshot().generationId == 1U);
    victorios::sys::ServiceGraph bundleGraph;
    uint32_t bundleGen = 1U;
    uint8_t bundleDigest[32] {};
    assert(victorios::sys::ServiceGenerationLoader::loadBundle(
               victorios::types::Span<const uint8_t>(
                   static_cast<const uint8_t*>(static_cast<const void*>(kProvJson)), sizeof(kProvJson) - 1U),
               strict, bundleGraph, bundleGen, bundleDigest)
        == victorios::sys::GenerationLoadError::Ok);

    sup.reset();
    graph.reset();

#ifdef VICTORIOS_BMC_VACUITY_PROBE
#if defined(CPROVER)
    __CPROVER_assert(0, "VANGUARD_VACUITY_PROBE");
#else
    __ESBMC_assert(0, "VANGUARD_VACUITY_PROBE");
#endif
#endif
    return 0;
}
