#include "victorios/sys/ServiceGraph.hpp"
#include "victorios/sys/ServiceManifestParser.hpp"

#include <gtest/gtest.h>
#include <string.h>

namespace {

using victorios::sys::compileServiceConfinement;
using victorios::sys::ConfinementBundle;
using victorios::sys::kRootSupervisorIdx;
using victorios::sys::PostureId;
using victorios::sys::PosturePolicy;
using victorios::sys::SecurityPostureParser;
using victorios::sys::ServiceGraph;
using victorios::sys::ServiceGraphError;
using victorios::sys::ServiceManifest;
using victorios::sys::ServiceManifestError;
using victorios::sys::ServiceManifestParser;

bool addJsonService(ServiceGraph& graph, const PosturePolicy& posture, const char* json) noexcept
{
    ServiceManifest manifest {};
    const victorios::types::Span<const uint8_t> span(
        static_cast<const uint8_t*>(static_cast<const void*>(json)), strlen(json));
    if (ServiceManifestParser::parse(span, manifest) != ServiceManifestError::Ok) {
        return false;
    }
    ConfinementBundle bundle {};
    if (!compileServiceConfinement(manifest, posture, bundle)) {
        return false;
    }
    return graph.addService(manifest, bundle) == ServiceGraphError::Ok;
}

TEST(ServiceGraphTest, ResolvesHeraldBosunDagAndReverseShutdownOrder)
{
    const PosturePolicy posture = SecurityPostureParser::resolvePolicy(PostureId::InternetService);
    ServiceGraph graph;
    EXPECT_EQ(graph.validateAndResolve(), ServiceGraphError::EmptyGraph);
    EXPECT_EQ(graph.startOrderAt(0U), kRootSupervisorIdx);
    EXPECT_EQ(graph.shutdownOrderAt(0U), kRootSupervisorIdx);

    const char* bosunJson  = R"({
        "name": "bosun",
        "version": 2,
        "binary": "/usr/bin/bosun",
        "pledge": ["stdio", "loopback"],
        "service": {
            "supervisor": "herald",
            "requires": [
                {"kind": "tcp_socket", "name": "herald.http", "port": 8080},
                {"kind": "vfs_path", "path": "/proc"}
            ]
        }
    })";
    const char* heraldJson = R"({
        "name": "herald",
        "version": 2,
        "binary": "/usr/bin/herald",
        "pledge": ["compute", "stdio", "loopback", "fs_read"],
        "service": {
            "supervisor": "root",
            "provides": [
                {"kind": "tcp_socket", "name": "herald.http", "port": 8080}
            ]
        }
    })";

    ASSERT_TRUE(addJsonService(graph, posture, bosunJson));
    ASSERT_TRUE(addJsonService(graph, posture, heraldJson));
    ASSERT_EQ(graph.validateAndResolve(), ServiceGraphError::Ok);
    EXPECT_TRUE(graph.isResolved());
    EXPECT_EQ(graph.serviceCount(), 2U);
    EXPECT_EQ(graph.edgeCount(), 1U);

    const size_t bosunIdx  = graph.findService("bosun");
    const size_t heraldIdx = graph.findService("herald");
    EXPECT_EQ(graph.findService(nullptr), 2U);
    EXPECT_EQ(graph.parentOf(heraldIdx), kRootSupervisorIdx);
    EXPECT_EQ(graph.parentOf(bosunIdx), static_cast<uint8_t>(heraldIdx));
    EXPECT_EQ(graph.startOrderAt(0U), static_cast<uint8_t>(heraldIdx));
    EXPECT_EQ(graph.startOrderAt(1U), static_cast<uint8_t>(bosunIdx));
    EXPECT_EQ(graph.shutdownOrderAt(0U), static_cast<uint8_t>(bosunIdx));
    EXPECT_EQ(graph.shutdownOrderAt(1U), static_cast<uint8_t>(heraldIdx));
    EXPECT_EQ(graph.edgeAt(0U).consumerIdx, static_cast<uint8_t>(bosunIdx));
    EXPECT_EQ(graph.edgeAt(0U).providerIdx, static_cast<uint8_t>(heraldIdx));
}

TEST(ServiceGraphTest, RejectsDuplicateCapabilityUnresolvedCycleAndEscalation)
{
    const PosturePolicy posture = SecurityPostureParser::resolvePolicy(PostureId::InternetService);

    // Duplicate port export.
    {
        ServiceGraph graph;
        ASSERT_TRUE(addJsonService(graph, posture,
            R"({"name":"a","version":2,"binary":"/bin/a","pledge":["stdio"],"service":{"provides":[{"kind":"tcp_socket","name":"a.http","port":8080}]}})"));
        ASSERT_TRUE(addJsonService(graph, posture,
            R"({"name":"b","version":2,"binary":"/bin/b","pledge":["stdio"],"service":{"provides":[{"kind":"tcp_socket","name":"b.http","port":8080}]}})"));
        EXPECT_EQ(graph.validateAndResolve(), ServiceGraphError::DuplicateCapability);
    }

    // Unresolved IPC import.
    {
        ServiceGraph graph;
        ASSERT_TRUE(addJsonService(graph, posture,
            R"({"name":"a","version":2,"binary":"/bin/a","pledge":["ipc"],"service":{"requires":[{"kind":"ipc_endpoint","name":"missing.ep"}]}})"));
        EXPECT_EQ(graph.validateAndResolve(), ServiceGraphError::UnresolvedCapability);
    }

    // Mutual dependency cycle.
    {
        ServiceGraph graph;
        ASSERT_TRUE(addJsonService(graph, posture,
            R"({"name":"a","version":2,"binary":"/bin/a","pledge":["ipc"],"service":{"provides":[{"kind":"ipc_endpoint","name":"a.ep"}],"requires":[{"kind":"ipc_endpoint","name":"b.ep"}]}})"));
        ASSERT_TRUE(addJsonService(graph, posture,
            R"({"name":"b","version":2,"binary":"/bin/b","pledge":["ipc"],"service":{"provides":[{"kind":"ipc_endpoint","name":"b.ep"}],"requires":[{"kind":"ipc_endpoint","name":"a.ep"}]}})"));
        EXPECT_EQ(graph.validateAndResolve(), ServiceGraphError::CycleDetected);
    }

    // Child confinement escalation past parent supervisor.
    {
        ServiceGraph graph;
        ASSERT_TRUE(addJsonService(
            graph, posture, R"({"name":"parent","version":2,"binary":"/bin/p","pledge":["stdio"],"service":{}})"));
        ASSERT_TRUE(addJsonService(graph, posture,
            R"({"name":"child","version":2,"binary":"/bin/c","pledge":["stdio","exec"],"service":{"supervisor":"parent"}})"));
        EXPECT_EQ(graph.validateAndResolve(), ServiceGraphError::ConfinementEscalation);
    }

    // Unknown supervisor name.
    {
        ServiceGraph graph;
        ASSERT_TRUE(addJsonService(graph, posture,
            R"({"name":"child","version":2,"binary":"/bin/c","pledge":["stdio"],"service":{"supervisor":"ghost"}})"));
        EXPECT_EQ(graph.validateAndResolve(), ServiceGraphError::UnknownSupervisor);
    }
}

TEST(ServiceGraphTest, RejectsSupervisionDepthBeyondFour)
{
    const PosturePolicy posture = SecurityPostureParser::resolvePolicy(PostureId::InternetService);
    ServiceGraph graph;
    ASSERT_TRUE(addJsonService(graph, posture,
        R"({"name":"s1","version":2,"binary":"/bin/s1","pledge":["stdio"],"service":{"supervisor":"root"}})"));
    ASSERT_TRUE(addJsonService(graph, posture,
        R"({"name":"s2","version":2,"binary":"/bin/s2","pledge":["stdio"],"service":{"supervisor":"s1"}})"));
    ASSERT_TRUE(addJsonService(graph, posture,
        R"({"name":"s3","version":2,"binary":"/bin/s3","pledge":["stdio"],"service":{"supervisor":"s2"}})"));
    ASSERT_TRUE(addJsonService(graph, posture,
        R"({"name":"s4","version":2,"binary":"/bin/s4","pledge":["stdio"],"service":{"supervisor":"s3"}})"));
    ASSERT_TRUE(addJsonService(graph, posture,
        R"({"name":"s5","version":2,"binary":"/bin/s5","pledge":["stdio"],"service":{"supervisor":"s4"}})"));
    EXPECT_EQ(graph.validateAndResolve(), ServiceGraphError::DepthExceeded);
    graph.reset();
    EXPECT_EQ(graph.serviceCount(), 0U);
}

TEST(ServiceGraphTest, RejectsInvalidCountsReservedRootNameAndRemoteSupervisionCycle)
{
    const PosturePolicy posture = SecurityPostureParser::resolvePolicy(PostureId::InternetService);

    // Corrupt provideCount / requireCount rejected in addService.
    {
        ServiceGraph graph;
        ServiceManifest corrupt {};
        corrupt.base.name[0] = 'x';
        corrupt.provideCount = 99U;
        ConfinementBundle empty {};
        EXPECT_EQ(graph.addService(corrupt, empty), ServiceGraphError::CapacityExceeded);
        corrupt.provideCount = 0U;
        corrupt.requireCount = 99U;
        EXPECT_EQ(graph.addService(corrupt, empty), ServiceGraphError::CapacityExceeded);
    }

    // Service cannot claim reserved built-in name "root".
    {
        ServiceGraph graph;
        EXPECT_FALSE(addJsonService(
            graph, posture, R"({"name":"root","version":2,"binary":"/bin/r","pledge":["stdio"],"service":{}})"));
    }

    // Remote supervision cycle C -> A -> B -> A must report CycleDetected, not DepthExceeded.
    {
        ServiceGraph graph;
        ASSERT_TRUE(addJsonService(graph, posture,
            R"({"name":"c","version":2,"binary":"/bin/c","pledge":["stdio"],"service":{"supervisor":"a"}})"));
        ASSERT_TRUE(addJsonService(graph, posture,
            R"({"name":"a","version":2,"binary":"/bin/a","pledge":["stdio"],"service":{"supervisor":"b"}})"));
        ASSERT_TRUE(addJsonService(graph, posture,
            R"({"name":"b","version":2,"binary":"/bin/b","pledge":["stdio"],"service":{"supervisor":"a"}})"));
        EXPECT_EQ(graph.validateAndResolve(), ServiceGraphError::CycleDetected);
    }
}

} // namespace
