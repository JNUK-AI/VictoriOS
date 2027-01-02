#include "victorios/sys/ServiceProcFmt.hpp"
#include "victorios/sys/ServiceManifestParser.hpp"

#include <gtest/gtest.h>
#include <string.h>
#include <string>

namespace {

using victorios::ipc::kSvcCallerBadge;
using victorios::ipc::kSvcControlBadge;
using victorios::ipc::SvcOp;
using victorios::ipc::SvcTelemetrySnapshot;
using victorios::sys::AuditEpochState;
using victorios::sys::AuditEventKind;
using victorios::sys::compileServiceConfinement;
using victorios::sys::ConfinementBundle;
using victorios::sys::formatBosunDenialLine;
using victorios::sys::PostureId;
using victorios::sys::PosturePolicy;
using victorios::sys::SecurityPostureParser;
using victorios::sys::ServiceAuditEvent;
using victorios::sys::ServiceGraph;
using victorios::sys::ServiceGraphError;
using victorios::sys::ServiceManifest;
using victorios::sys::ServiceManifestError;
using victorios::sys::ServiceManifestParser;
using victorios::sys::ServiceProcFmt;
using victorios::sys::ServiceSupervisor;
using victorios::sys::verifyAuditChain;

TEST(ServiceProcFmtTest, PopulatesAndFormatsServicesSnapshotAndEmptyState)
{
    ServiceSupervisor sup;
    SvcTelemetrySnapshot emptySnap {};
    ServiceProcFmt::populateSnapshot(sup, emptySnap);
    EXPECT_EQ(emptySnap.generationId, 0U);
    EXPECT_EQ(emptySnap.serviceCount, 0U);

    char out[1024] {};
    EXPECT_EQ(ServiceProcFmt::formatServicesTable(emptySnap, nullptr, sizeof(out)), 0U);
    EXPECT_EQ(ServiceProcFmt::formatServicesTable(emptySnap, out, 0U), 0U);
    const size_t emptyLen = ServiceProcFmt::formatServicesTable(emptySnap, out, sizeof(out));
    EXPECT_GT(emptyLen, 40U);
    EXPECT_NE(std::string(out, emptyLen).find("Generation:     0"), std::string::npos);

    const PosturePolicy posture = SecurityPostureParser::resolvePolicy(PostureId::InternetService);
    const char* heraldJson      = R"({
        "name": "herald",
        "version": 2,
        "binary": "/usr/bin/herald",
        "pledge": ["stdio", "loopback"],
        "service": {
            "tier": "standby",
            "criticality": "critical",
            "readiness_mode": "immediate",
            "provides": [{"kind": "tcp_socket", "name": "herald.http", "port": 8080}]
        }
    })";
    ServiceManifest m {};
    ASSERT_EQ(ServiceManifestParser::parse(
                  victorios::types::Span<const uint8_t>(
                      static_cast<const uint8_t*>(static_cast<const void*>(heraldJson)), strlen(heraldJson)),
                  m),
        ServiceManifestError::Ok);
    ConfinementBundle bundle {};
    ASSERT_TRUE(compileServiceConfinement(m, posture, bundle));

    ServiceGraph graph;
    ASSERT_EQ(graph.addService(m, bundle), ServiceGraphError::Ok);
    ASSERT_EQ(graph.validateAndResolve(), ServiceGraphError::Ok);
    ASSERT_TRUE(sup.commitGeneration(graph, 7U));
    ASSERT_TRUE(sup.requestStart(0U, 42ULL, 10ULL));
    ASSERT_TRUE(sup.registerStandbyReplica(0U, 43ULL));
    ASSERT_TRUE(sup.markActiveGenerationGood());

    SvcTelemetrySnapshot liveSnap {};
    ServiceProcFmt::populateSnapshot(sup, liveSnap);
    EXPECT_EQ(liveSnap.generationId, 7U);
    EXPECT_EQ(liveSnap.serviceCount, 1U);
    EXPECT_EQ(liveSnap.knownGood, 1U);
    EXPECT_EQ(liveSnap.rows[0].primaryPid, 42ULL);
    EXPECT_EQ(liveSnap.rows[0].standbyPid, 43ULL);

    const size_t liveLen = ServiceProcFmt::formatServicesTable(liveSnap, out, sizeof(out));
    const std::string text(out, liveLen);
    EXPECT_NE(text.find("Generation:     7"), std::string::npos);
    EXPECT_NE(text.find("KnownGood:      1"), std::string::npos);
    EXPECT_NE(text.find("svc=herald state=ready tier=standby pid=42 standby=43 restarts=0"), std::string::npos);

    EXPECT_NE(kSvcCallerBadge, kSvcControlBadge);
    EXPECT_EQ(static_cast<uint64_t>(SvcOp::Shutdown), 0x6FFULL);

    // Non-null-terminated wire row.name must be bounded safely without OOB read.
    SvcTelemetrySnapshot unterminatedSnap {};
    unterminatedSnap.generationId = 1U;
    unterminatedSnap.serviceCount = 1U;
    memset(unterminatedSnap.rows[0].name, 'A', sizeof(unterminatedSnap.rows[0].name));
    const size_t safeLen = ServiceProcFmt::formatServicesTable(unterminatedSnap, out, sizeof(out));
    const std::string safeText(out, safeLen);
    EXPECT_NE(safeText.find("svc=AAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAA state=stopped"), std::string::npos);
}

TEST(ServiceProcFmtTest, SealsAndVerifiesForwardSecureServiceLifecycleAudit)
{
    AuditEpochState audit {};
    for (size_t i = 0U; i < 32U; ++i) {
        audit.epochKey[i] = static_cast<uint8_t>(i + 1U);
    }
    uint8_t key0[32] {};
    uint8_t prevMac[32] {};
    memcpy(key0, audit.epochKey, 32U);
    memcpy(prevMac, audit.chainMac, 32U);

    uint8_t mac[32] {};
    ASSERT_TRUE(ServiceProcFmt::sealLifecycleAudit(audit, 3U, ServiceAuditEvent::GenerationCommitted, mac));
    EXPECT_EQ(audit.epoch, 1ULL);
    EXPECT_EQ(audit.recordCount, 1ULL);

    const uint32_t expectedSubject = (3U << 8U) | static_cast<uint32_t>(ServiceAuditEvent::GenerationCommitted);
    EXPECT_TRUE(verifyAuditChain(key0, prevMac, AuditEventKind::ServiceLifecycle, expectedSubject, mac));

    char line[64] {};
    const size_t lineLen = formatBosunDenialLine(AuditEventKind::ServiceLifecycle, expectedSubject, line, sizeof(line));
    EXPECT_GT(lineLen, 16U);
    EXPECT_NE(std::string(line, lineLen).find("sec_event=service id=00000301"), std::string::npos);
}

} // namespace
