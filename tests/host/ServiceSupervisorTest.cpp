#include "victorios/sys/ServiceSupervisor.hpp"
#include "victorios/sys/ServiceManifestParser.hpp"

#include <gtest/gtest.h>
#include <string.h>

namespace {

using victorios::sys::compileServiceConfinement;
using victorios::sys::ConfinementBundle;
using victorios::sys::ManagedServiceState;
using victorios::sys::PostureId;
using victorios::sys::PosturePolicy;
using victorios::sys::SecurityPostureParser;
using victorios::sys::ServiceGraph;
using victorios::sys::ServiceGraphError;
using victorios::sys::ServiceManifest;
using victorios::sys::ServiceManifestError;
using victorios::sys::ServiceManifestParser;
using victorios::sys::ServiceSupervisor;
using victorios::sys::SupervisorActionKind;

bool addJson(ServiceGraph& g, const PosturePolicy& p, const char* json) noexcept
{
    ServiceManifest m {};
    const victorios::types::Span<const uint8_t> sp(
        static_cast<const uint8_t*>(static_cast<const void*>(json)), strlen(json));
    ConfinementBundle b {};
    return (ServiceManifestParser::parse(sp, m) == ServiceManifestError::Ok) && compileServiceConfinement(m, p, b)
        && (g.addService(m, b) == ServiceGraphError::Ok);
}

TEST(ServiceSupervisorTest, DependencyGatingStandbyCutoverAndGracefulDrain)
{
    const PosturePolicy posture = SecurityPostureParser::resolvePolicy(PostureId::InternetService);
    ServiceGraph graph;
    ASSERT_TRUE(addJson(graph, posture,
        R"({"name":"herald","version":2,"binary":"/usr/bin/herald","pledge":["stdio","loopback"],"service":{"tier":"standby","criticality":"critical","readiness_mode":"notify_fd","readiness_timeout_ms":1000,"max_restarts":2,"provides":[{"kind":"tcp_socket","name":"herald.http","port":8080}]}})"));
    ASSERT_TRUE(addJson(graph, posture,
        R"({"name":"bosun","version":2,"binary":"/usr/bin/bosun","pledge":["stdio","loopback"],"service":{"tier":"supervised","criticality":"important","readiness_mode":"immediate","requires":[{"kind":"tcp_socket","name":"herald.http","port":8080}]}})"));
    ASSERT_EQ(graph.validateAndResolve(), ServiceGraphError::Ok);

    ServiceSupervisor sup;
    uint8_t digest[32] {};
    ASSERT_TRUE(sup.commitGeneration(graph, 1U, digest));
    EXPECT_TRUE(sup.hasActiveGeneration());
    EXPECT_EQ(sup.generationCount(), 1U);

    // Consumer cannot start before provider reaches Ready.
    EXPECT_FALSE(sup.requestStart(1U, 200ULL, 10ULL));

    // Start provider and register warm standby replica.
    ASSERT_TRUE(sup.requestStart(0U, 100ULL, 10ULL));
    EXPECT_EQ(sup.slotAt(0U).state, ManagedServiceState::Starting);
    EXPECT_FALSE(sup.hasReadinessTimedOut(0U, 50ULL, 100ULL));
    EXPECT_TRUE(sup.hasReadinessTimedOut(0U, 120ULL, 100ULL));
    ASSERT_TRUE(sup.registerStandbyReplica(0U, 101ULL));
    EXPECT_FALSE(sup.registerStandbyReplica(1U, 201ULL)); // Not Standby tier.
    ASSERT_TRUE(sup.markReady(0U));
    EXPECT_TRUE(sup.markActiveGenerationGood());
    EXPECT_TRUE(sup.activeSnapshot().knownGood);

    // Consumer starts immediately into Ready.
    ASSERT_TRUE(sup.requestStart(1U, 200ULL, 20ULL));
    EXPECT_EQ(sup.slotAt(1U).state, ManagedServiceState::Ready);

    // Abnormal exit of standby primary cuts over to PID 101 without entering Failed.
    SupervisorActionKind action = SupervisorActionKind::None;
    ASSERT_TRUE(sup.recordExit(0U, 11LL, 30ULL, 100ULL, action));
    EXPECT_EQ(action, SupervisorActionKind::CutoverStandby);
    EXPECT_EQ(sup.slotAt(0U).state, ManagedServiceState::Ready);
    EXPECT_EQ(sup.slotAt(0U).primaryPid, 101ULL);
    EXPECT_FALSE(sup.slotAt(0U).standbyReady);

    // Graceful reverse-topological drain.
    ASSERT_TRUE(sup.beginDraining(1U, 40ULL, 20ULL));
    bool forceKill = false;
    EXPECT_FALSE(sup.completeDrain(1U, 50ULL, false, forceKill));
    ASSERT_TRUE(sup.completeDrain(1U, 65ULL, false, forceKill));
    EXPECT_TRUE(forceKill);
    EXPECT_EQ(sup.slotAt(1U).state, ManagedServiceState::Stopped);

    ASSERT_TRUE(sup.beginDraining(0U, 70ULL, 20ULL));
    ASSERT_TRUE(sup.completeDrain(0U, 75ULL, true, forceKill));
    EXPECT_FALSE(forceKill);
    EXPECT_EQ(sup.slotAt(0U).state, ManagedServiceState::Stopped);
}

TEST(ServiceSupervisorTest, TreeEscalationAndCriticalRollbackToKnownGoodGeneration)
{
    const PosturePolicy posture = SecurityPostureParser::resolvePolicy(PostureId::InternetService);

    // Generation 1: known-good baseline.
    ServiceGraph g1;
    ASSERT_TRUE(addJson(g1, posture,
        R"({"name":"init_task","version":2,"binary":"/bin/ok","pledge":["stdio"],"service":{"tier":"oneshot","criticality":"critical","readiness_mode":"immediate"}})"));
    ASSERT_EQ(g1.validateAndResolve(), ServiceGraphError::Ok);

    ServiceSupervisor sup;
    uint8_t d1[32] {};
    ASSERT_TRUE(sup.commitGeneration(g1, 1U, d1));
    ASSERT_TRUE(sup.requestStart(0U, 10ULL, 1ULL));
    SupervisorActionKind act = SupervisorActionKind::None;
    ASSERT_TRUE(sup.recordExit(0U, 0LL, 2ULL, 100ULL, act));
    EXPECT_EQ(sup.slotAt(0U).state, ManagedServiceState::Ready); // Oneshot holds Ready on exit 0.
    ASSERT_TRUE(sup.markActiveGenerationGood());

    // Generation 2: supervisor tree with OneForAll + critical service that exhausts restarts.
    ServiceGraph g2;
    ASSERT_TRUE(addJson(g2, posture,
        R"({"name":"sup","version":2,"binary":"/bin/sup","pledge":["stdio","ipc"],"service":{"strategy":"one_for_all","readiness_mode":"immediate"}})"));
    ASSERT_TRUE(addJson(g2, posture,
        R"({"name":"w1","version":2,"binary":"/bin/w1","pledge":["stdio"],"service":{"supervisor":"sup","criticality":"critical","readiness_mode":"immediate","max_restarts":1,"base_backoff_ms":100}})"));
    ASSERT_TRUE(addJson(g2, posture,
        R"({"name":"w2","version":2,"binary":"/bin/w2","pledge":["stdio"],"service":{"supervisor":"sup","criticality":"optional","readiness_mode":"immediate","max_restarts":2,"base_backoff_ms":100}})"));
    ASSERT_EQ(g2.validateAndResolve(), ServiceGraphError::Ok);

    uint8_t d2[32] {};
    ASSERT_TRUE(sup.commitGeneration(g2, 2U, d2));
    EXPECT_NE(memcmp(d1, d2, 32U), 0);
    ASSERT_TRUE(sup.requestStart(0U, 20ULL, 10ULL));
    ASSERT_TRUE(sup.requestStart(1U, 21ULL, 11ULL));
    ASSERT_TRUE(sup.requestStart(2U, 22ULL, 12ULL));

    // First crash of w1 triggers OneForAll sibling restart of w2.
    ASSERT_TRUE(sup.recordExit(1U, 1LL, 20ULL, 100ULL, act));
    EXPECT_EQ(act, SupervisorActionKind::SpawnPrimary);
    EXPECT_EQ(sup.slotAt(1U).state, ManagedServiceState::Restarting);
    EXPECT_EQ(sup.slotAt(2U).state, ManagedServiceState::Restarting);
    EXPECT_FALSE(sup.canRestartNow(1U, 25ULL));
    EXPECT_TRUE(sup.canRestartNow(1U, 35ULL));

    // Respawn w1, then exhaust restart budget -> automatic rollback to known-good generation 1!
    ASSERT_TRUE(sup.requestStart(1U, 23ULL, 35ULL));
    ASSERT_TRUE(sup.recordExit(1U, 1LL, 40ULL, 100ULL, act));
    EXPECT_EQ(act, SupervisorActionKind::RollbackGeneration);
    EXPECT_EQ(sup.activeSnapshot().generationId, 1U);
    EXPECT_EQ(sup.rollbackCount(), 1U);
    EXPECT_FALSE(sup.emergencyShellRequired());
}

TEST(ServiceSupervisorTest, CriticalFailureWithoutPriorGenerationTriggersEmergencyShell)
{
    const PosturePolicy posture = SecurityPostureParser::resolvePolicy(PostureId::InternetService);
    ServiceGraph g1;
    ASSERT_TRUE(addJson(g1, posture,
        R"({"name":"core","version":2,"binary":"/bin/core","pledge":["stdio"],"service":{"criticality":"critical","readiness_mode":"immediate","max_restarts":0}})"));
    ASSERT_EQ(g1.validateAndResolve(), ServiceGraphError::Ok);

    ServiceSupervisor sup;
    EXPECT_FALSE(sup.commitGeneration(g1, 0U));
    ASSERT_TRUE(sup.commitGeneration(g1, 1U));
    ASSERT_TRUE(sup.requestStart(0U, 50ULL, 1ULL));

    SupervisorActionKind act = SupervisorActionKind::None;
    ASSERT_TRUE(sup.recordExit(0U, 9LL, 5ULL, 100ULL, act));
    EXPECT_EQ(act, SupervisorActionKind::EmergencyShell);
    EXPECT_TRUE(sup.emergencyShellRequired());

    sup.reset();
    EXPECT_FALSE(sup.hasActiveGeneration());
    EXPECT_FALSE(sup.emergencyShellRequired());
}

TEST(ServiceSupervisorTest, MultiRollbackNeverRollsForwardAndCommitTruncatesRolledBackTail)
{
    const PosturePolicy posture = SecurityPostureParser::resolvePolicy(PostureId::InternetService);
    ServiceGraph g1;
    ASSERT_TRUE(addJson(g1, posture,
        R"({"name":"s1","version":2,"binary":"/bin/s1","pledge":["stdio"],"service":{"criticality":"critical","readiness_mode":"immediate","max_restarts":0}})"));
    ASSERT_EQ(g1.validateAndResolve(), ServiceGraphError::Ok);

    ServiceGraph g2;
    ASSERT_TRUE(addJson(g2, posture,
        R"({"name":"s2","version":2,"binary":"/bin/s2","pledge":["stdio"],"service":{"criticality":"critical","readiness_mode":"immediate","max_restarts":0}})"));
    ASSERT_EQ(g2.validateAndResolve(), ServiceGraphError::Ok);

    ServiceGraph g3;
    ASSERT_TRUE(addJson(g3, posture,
        R"({"name":"s3","version":2,"binary":"/bin/s3","pledge":["stdio"],"service":{"criticality":"critical","readiness_mode":"immediate","max_restarts":0}})"));
    ASSERT_EQ(g3.validateAndResolve(), ServiceGraphError::Ok);

    ServiceSupervisor sup;
    ASSERT_TRUE(sup.commitGeneration(g1, 1U));
    ASSERT_TRUE(sup.requestStart(0U, 10ULL, 1ULL));
    ASSERT_TRUE(sup.markActiveGenerationGood());
    ASSERT_TRUE(sup.commitGeneration(g2, 2U));
    ASSERT_TRUE(sup.commitGeneration(g3, 3U));

    // Rollback from gen 3 jumps to known-good gen 1.
    ASSERT_TRUE(sup.rollbackGeneration());
    EXPECT_EQ(sup.activeSnapshot().generationId, 1U);

    // Second rollback MUST NOT roll forward to gen 3 or gen 2; must latch EmergencyShell.
    EXPECT_FALSE(sup.rollbackGeneration());
    EXPECT_TRUE(sup.emergencyShellRequired());

    // Committing gen 4 after rollback truncates discarded tail cleanly.
    ASSERT_TRUE(sup.commitGeneration(g2, 4U));
    EXPECT_FALSE(sup.emergencyShellRequired());
    EXPECT_EQ(sup.generationCount(), 2U);
    EXPECT_EQ(sup.activeSnapshot().generationId, 4U);
    ASSERT_TRUE(sup.rollbackGeneration());
    EXPECT_EQ(sup.activeSnapshot().generationId, 1U);
}

TEST(ServiceSupervisorTest, TransitivePauseDependentsSiblingMaxRestartsBackoffAndRestart)
{
    const PosturePolicy posture = SecurityPostureParser::resolvePolicy(PostureId::InternetService);

    // Chain A -> B -> C where A has max_restarts=0 (non-critical).
    ServiceGraph chain;
    ASSERT_TRUE(addJson(chain, posture,
        R"({"name":"a","version":2,"binary":"/bin/a","pledge":["stdio","ipc"],"service":{"criticality":"important","readiness_mode":"immediate","max_restarts":0,"provides":[{"kind":"ipc_endpoint","name":"a.ep"}]}})"));
    ASSERT_TRUE(addJson(chain, posture,
        R"({"name":"b","version":2,"binary":"/bin/b","pledge":["stdio","ipc"],"service":{"readiness_mode":"immediate","requires":[{"kind":"ipc_endpoint","name":"a.ep"}],"provides":[{"kind":"ipc_endpoint","name":"b.ep"}]}})"));
    ASSERT_TRUE(addJson(chain, posture,
        R"({"name":"c","version":2,"binary":"/bin/c","pledge":["stdio","ipc"],"service":{"readiness_mode":"immediate","requires":[{"kind":"ipc_endpoint","name":"b.ep"}]}})"));
    ASSERT_EQ(chain.validateAndResolve(), ServiceGraphError::Ok);

    ServiceSupervisor sup;
    ASSERT_TRUE(sup.commitGeneration(chain, 1U));
    ASSERT_TRUE(sup.requestStart(0U, 10ULL, 1ULL));
    ASSERT_TRUE(sup.requestStart(1U, 11ULL, 2ULL));
    ASSERT_TRUE(sup.requestStart(2U, 12ULL, 3ULL));

    // A fails permanently -> both direct dependent B and transitive dependent C must stop.
    SupervisorActionKind act = SupervisorActionKind::None;
    ASSERT_TRUE(sup.recordExit(0U, 1LL, 10ULL, 100ULL, act));
    EXPECT_EQ(sup.slotAt(0U).state, ManagedServiceState::Failed);
    EXPECT_EQ(sup.slotAt(1U).state, ManagedServiceState::Stopped);
    EXPECT_EQ(sup.slotAt(2U).state, ManagedServiceState::Stopped);

    // Duplicate exit on Failed/Stopped slot is rejected.
    EXPECT_FALSE(sup.recordExit(0U, 1LL, 11ULL, 100ULL, act));
    EXPECT_FALSE(sup.recordExit(1U, 1LL, 11ULL, 100ULL, act));

    // Explicit operator restart resets Failed slot into immediate Restarting.
    ASSERT_TRUE(sup.requestRestart(0U, 20ULL));
    EXPECT_EQ(sup.slotAt(0U).state, ManagedServiceState::Restarting);
    EXPECT_EQ(sup.slotAt(0U).restartCount, 0U);
    ASSERT_TRUE(sup.requestStart(0U, 13ULL, 20ULL));
    EXPECT_EQ(sup.slotAt(0U).state, ManagedServiceState::Ready);

    // OneForAll sibling with max_restarts=0 latches Failed instead of exceeding budget.
    ServiceGraph tree;
    ASSERT_TRUE(addJson(tree, posture,
        R"({"name":"sup","version":2,"binary":"/bin/sup","pledge":["stdio","ipc"],"service":{"strategy":"one_for_all","readiness_mode":"immediate"}})"));
    ASSERT_TRUE(addJson(tree, posture,
        R"({"name":"w1","version":2,"binary":"/bin/w1","pledge":["stdio"],"service":{"supervisor":"sup","readiness_mode":"immediate","max_restarts":2,"base_backoff_ms":200}})"));
    ASSERT_TRUE(addJson(tree, posture,
        R"({"name":"w2","version":2,"binary":"/bin/w2","pledge":["stdio"],"service":{"supervisor":"sup","readiness_mode":"immediate","max_restarts":0,"base_backoff_ms":200}})"));
    ASSERT_EQ(tree.validateAndResolve(), ServiceGraphError::Ok);
    ASSERT_TRUE(sup.commitGeneration(tree, 2U));
    ASSERT_TRUE(sup.requestStart(0U, 20ULL, 1ULL));
    ASSERT_TRUE(sup.requestStart(1U, 21ULL, 2ULL));
    ASSERT_TRUE(sup.requestStart(2U, 22ULL, 3ULL));

    ASSERT_TRUE(sup.recordExit(1U, 1LL, 10ULL, 100ULL, act));
    EXPECT_EQ(sup.slotAt(1U).state, ManagedServiceState::Restarting);
    EXPECT_EQ(sup.slotAt(2U).state, ManagedServiceState::Failed);
    EXPECT_EQ(sup.slotAt(2U).restartCount, 0U);

    // requestStart must enforce backoff deadline on Restarting slot.
    EXPECT_FALSE(sup.requestStart(1U, 23ULL, 15ULL));
    ASSERT_TRUE(sup.requestStart(1U, 23ULL, 35ULL));

    // Extreme timerHz must not overflow msToTicks.
    EXPECT_FALSE(sup.hasReadinessTimedOut(1U, 40ULL, UINT64_MAX));
}

} // namespace
