#pragma once

#include "victorios/abi/Syscall.hpp"
#include "victorios/sys/RedundancyConfig.hpp"
#include "victorios/sys/RedundancyVoter.hpp"

#include <stddef.h>
#include <stdint.h>

namespace victorios::sys {

/// @brief Runtime role assigned to one replica slot inside a redundancy group.
/// @satisfies VICTORIOS-REDUND-002-01
enum class ReplicaRole : uint8_t {
    /// @brief Unallocated replica slot.
    Empty = 0U,
    /// @brief Exclusive active primary holding the open output gate (`V == 1`).
    ActivePrimary = 1U,
    /// @brief Active voting replica submitting outputs to `RedundancyVoter` (`V >= 2`).
    ActiveVoter = 2U,
    /// @brief Synchronised hot-standby shadow with its output gate strictly closed.
    HotStandby = 3U,
    /// @brief Sole surviving safety replica after Simplex fallback.
    SimplexSafe = 4U,
    /// @brief Failed or dissenting replica permanently revoked until replaced.
    Quarantined = 5U,
    /// @brief Replica undergoing clean re-initialisation before joining as `HotStandby`.
    Restarting = 6U
};

/// @brief Cause recorded when a replica is revoked and quarantined.
/// @satisfies VICTORIOS-REDUND-002-01
enum class FaultReason : uint8_t {
    /// @brief No fault observed on this replica.
    None = 0U,
    /// @brief Replica missed its configured heartbeat deadline.
    HeartbeatTimeout = 1U,
    /// @brief Replica process exited abnormally.
    ProcessExit = 2U,
    /// @brief Replica output diverged from the committed quorum.
    VoteDivergence = 3U,
    /// @brief Uncorrectable `EDAC` memory error affected this replica's address space.
    EdacUncorrectable = 4U,
    /// @brief Operator or supervisor explicitly revoked this replica.
    ManualRevoke = 5U,
    /// @brief Replica exceeded its in-flight IPC handler deadline.
    InflightTimeout = 6U
};

/// @brief State descriptor for one replica inside a redundancy group.
/// @satisfies VICTORIOS-REDUND-002-01
struct ReplicaSlot {
    /// @brief Stable replica index in `[0, kMaxRedundancyReplicas)`.
    uint32_t replicaId { 0U };
    /// @brief Thread identifier bound to this replica, or zero when empty.
    uint64_t tid { 0ULL };
    /// @brief Address-space `PML4` physical address owned by this replica.
    uint64_t pml4Phys { 0ULL };
    /// @brief Assigned logical `SMP` core index for disjoint fault containment.
    uint32_t cpuAffinity { 0U };
    /// @brief Output capability slot gated by this supervisor.
    uint32_t outputCapSlot { 0U };
    /// @brief Scheduler tick of the latest observed heartbeat.
    uint64_t lastHeartbeatTick { 0ULL };
    /// @brief Scheduler tick when the currently observed in-flight IPC call began.
    uint64_t inflightSinceTick { 0ULL };
    /// @brief Sequence number of the currently observed in-flight IPC call.
    uint64_t lastInflightSeq { 0ULL };
    /// @brief Cumulative fault count observed on this slot.
    uint32_t faultCount { 0U };
    /// @brief Current runtime role of this replica.
    ReplicaRole role { ReplicaRole::Empty };
    /// @brief Most recent fault reason recorded on this replica.
    FaultReason lastFault { FaultReason::None };
    /// @brief True while the replica holds an active synchronous IPC reply target.
    bool inflightActive { false };
    /// @brief True only when this replica holds exclusive permission to emit external outputs.
    bool outputGateOpen { false };
};

/// @brief Complete state of one managed `(V, K, S)` redundancy group.
/// @satisfies VICTORIOS-REDUND-002-01
struct RedundancyGroup {
    /// @brief Validated group specification and policy flags.
    RedundancyGroupSpec spec {};
    /// @brief Fixed replica table covering active voters and hot-standby shadows.
    ReplicaSlot replicas[kMaxRedundancyReplicas] {};
    /// @brief Configured total replica count (`V + S`).
    uint8_t replicaCount { 0U };
    /// @brief True when quorum loss forced safe Simplex fallback mode.
    bool inSimplexFallback { false };
    /// @brief True when this group slot holds an active configuration.
    bool active { false };
};

/// @brief Fixed-capacity supervisor table enforcing capability-gated `(V, K, S)` failover.
/// @tparam MaxGroups Maximum concurrently supervised redundancy groups.
/// @satisfies VICTORIOS-REDUND-002-01
template <size_t MaxGroups = kMaxRedundancyGroups> class RedundancyGroupTable {
public:
    /// @brief Construct an empty redundancy group table with zeroed telemetry.
    constexpr RedundancyGroupTable() noexcept = default;

    /// @brief Register or reconfigure a group from `spec`, assigning disjoint `SMP` core affinities.
    /// @param spec Validated group specification.
    /// @param cpuCount Online logical `CPU` count (at least `1`).
    /// @return True when registered cleanly, or false on invalid tuple or full table.
    bool configureGroup(const RedundancyGroupSpec& spec, uint32_t cpuCount) noexcept
    {
        if ((spec.serviceId == 0U) || !RedundancyConfigParser::isValidTuple(spec.voters, spec.quorum, spec.standbys))
            return false;
        const int32_t existing = findGroupIndex(spec.serviceId);
        const int32_t idx      = existing >= 0 ? existing : findFreeGroupIndex();
        if (idx < 0)
            return false;

        RedundancyGroup& g = m_groups[static_cast<size_t>(idx)];
        clearGroup(g);
        g.spec              = spec;
        g.replicaCount      = static_cast<uint8_t>(spec.voters + spec.standbys);
        g.active            = spec.enabled;
        const uint32_t cpus = cpuCount == 0U ? 1U : cpuCount;
        for (uint8_t r = 0U; r < g.replicaCount; ++r) {
            g.replicas[r].replicaId   = r;
            g.replicas[r].cpuAffinity = spec.distinctCpuAffinity ? (static_cast<uint32_t>(r) % cpus) : 0U;
        }
        return true;
    }

    /// @brief Bind a running replica instance into its configured initial role.
    /// @param serviceId Target group service identifier.
    /// @param replicaIdx Replica index in `[0, replicaCount)`.
    /// @param tid Non-zero thread identifier.
    /// @param pml4Phys Owning `PML4` physical address (zero allowed for host tests).
    /// @param nowTick Current scheduler timer tick.
    /// @return True when attached cleanly without violating single-gate exclusion.
    bool attachReplica(
        uint32_t serviceId, uint32_t replicaIdx, uint64_t tid, uint64_t pml4Phys, uint64_t nowTick) noexcept
    {
        RedundancyGroup* const g = findGroupMut(serviceId);
        if ((g == nullptr) || !g->active || (replicaIdx >= g->replicaCount) || (tid == 0ULL))
            return false;
        ReplicaSlot& slot = g->replicas[replicaIdx];
        slot.replicaId    = replicaIdx;
        slot.tid          = tid;
        slot.pml4Phys     = pml4Phys;
        resetSlotTiming(slot, nowTick);
        slot.lastFault = FaultReason::None;
        assignInitialRole(*g, slot, replicaIdx);
        return true;
    }

    /// @brief Refresh the heartbeat timestamp of a live, non-quarantined replica.
    /// @param serviceId Target group service identifier.
    /// @param replicaIdx Replica index in `[0, replicaCount)`.
    /// @param nowTick Current scheduler timer tick.
    /// @return True when the heartbeat updated a healthy replica.
    bool recordHeartbeat(uint32_t serviceId, uint32_t replicaIdx, uint64_t nowTick) noexcept
    {
        RedundancyGroup* const g = findGroupMut(serviceId);
        if ((g == nullptr) || !g->active || (replicaIdx >= g->replicaCount))
            return false;
        ReplicaSlot& slot = g->replicas[replicaIdx];
        if ((slot.role == ReplicaRole::Empty) || (slot.role == ReplicaRole::Quarantined))
            return false;
        slot.lastHeartbeatTick = nowTick;
        return true;
    }

    /// @brief Revoke and quarantine a faulty replica first, then promote a standby or Simplex fallback.
    /// @param serviceId Target group service identifier.
    /// @param replicaIdx Replica index in `[0, replicaCount)`.
    /// @param reason Fault cause triggering revocation.
    /// @param nowTick Current scheduler timer tick.
    /// @return True when the fault transitioned a live replica cleanly.
    bool reportReplicaFault(uint32_t serviceId, uint32_t replicaIdx, FaultReason reason, uint64_t nowTick) noexcept
    {
        RedundancyGroup* const g = findGroupMut(serviceId);
        if ((g == nullptr) || !g->active || (replicaIdx >= g->replicaCount))
            return false;
        ReplicaSlot& slot = g->replicas[replicaIdx];
        if ((slot.role == ReplicaRole::Empty) || (slot.role == ReplicaRole::Quarantined))
            return false;
        revokeAndRecover(*g, slot, reason, nowTick);
        return true;
    }

    /// @brief Refresh a replica heartbeat using unforgeable kernel `(tid, pml4Phys)` identity.
    /// @param tid Calling thread identifier.
    /// @param pml4Phys Calling address-space `PML4` physical address.
    /// @param nowTick Current scheduler timer tick.
    /// @param outWakeTicks Output recommended idle receive timeout in ticks.
    /// @return True when a live replica matched and refreshed its heartbeat.
    bool recordHeartbeatByIdentity(uint64_t tid, uint64_t pml4Phys, uint64_t nowTick, uint64_t& outWakeTicks) noexcept
    {
        outWakeTicks = 0ULL;
        if ((tid == 0ULL) || (pml4Phys == 0ULL))
            return false;
        for (size_t i = 0U; i < MaxGroups; ++i) {
            if (!m_groups[i].active)
                continue;
            for (uint8_t r = 0U; r < m_groups[i].replicaCount; ++r) {
                ReplicaSlot& slot = m_groups[i].replicas[r];
                if ((slot.tid == tid) && (slot.pml4Phys == pml4Phys) && (slot.role != ReplicaRole::Empty)
                    && (slot.role != ReplicaRole::Quarantined)) {
                    slot.lastHeartbeatTick = nowTick;
                    outWakeTicks
                        = RedundancyConfigParser::recommendedIdleWakeTicks(m_groups[i].spec.heartbeatTimeoutTicks);
                    return true;
                }
            }
        }
        return false;
    }

    /// @brief Update the lock-free sampled in-flight IPC state for one replica slot.
    /// @param serviceId Target group service identifier.
    /// @param replicaIdx Replica index in `[0, replicaCount)`.
    /// @param inFlight True while the replica owns an active reply target.
    /// @param reqSeq Monotonic sequence counter for the active IPC request.
    /// @param nowTick Current scheduler timer tick.
    /// @return True when updated on a live replica slot.
    bool updateReplicaInflight(
        uint32_t serviceId, uint32_t replicaIdx, bool inFlight, uint64_t reqSeq, uint64_t nowTick) noexcept
    {
        RedundancyGroup* const g = findGroupMut(serviceId);
        if ((g == nullptr) || !g->active || (replicaIdx >= g->replicaCount))
            return false;
        ReplicaSlot& slot = g->replicas[replicaIdx];
        if ((slot.role == ReplicaRole::Empty) || (slot.role == ReplicaRole::Quarantined))
            return false;
        if (!inFlight) {
            slot.inflightActive    = false;
            slot.inflightSinceTick = 0ULL;
            return true;
        }
        if (!slot.inflightActive || (slot.lastInflightSeq != reqSeq)) {
            slot.inflightActive    = true;
            slot.lastInflightSeq   = reqSeq;
            slot.inflightSinceTick = nowTick;
        }
        return true;
    }

    /// @brief Scan active replicas for expired idle or in-flight watchdogs and trigger cutover.
    /// @param nowTick Current scheduler timer tick.
    /// @param outExpiredPml4s Optional output buffer receiving expired `PML4` addresses.
    /// @param maxOut Capacity of `outExpiredPml4s`.
    /// @param outExpiredReasons Optional output buffer receiving the matching `FaultReason`.
    /// @return Total number of replicas revoked for watchdog expiry.
    size_t checkHeartbeats(uint64_t nowTick, uint64_t* outExpiredPml4s = nullptr, size_t maxOut = 0U,
        FaultReason* outExpiredReasons = nullptr) noexcept
    {
        size_t tripped  = 0U;
        size_t outCount = 0U;
        for (size_t i = 0U; i < MaxGroups; ++i) {
            if (!m_groups[i].active)
                continue;
            tripped += checkGroupHeartbeats(m_groups[i], nowTick, outExpiredPml4s, maxOut, outCount, outExpiredReasons);
        }
        return tripped;
    }

    /// @brief Revoke and cut over any replica owning `pml4Phys` after an uncorrectable `EDAC` error.
    /// @param pml4Phys Physical `PML4` address experiencing an `EDAC` `UE`.
    /// @param nowTick Current scheduler timer tick.
    /// @return Total number of replicas cut over.
    size_t reportEdacUeByPml4(uint64_t pml4Phys, uint64_t nowTick) noexcept
    {
        if (pml4Phys == 0ULL)
            return 0U;
        size_t cutovers = 0U;
        for (size_t i = 0U; i < MaxGroups; ++i) {
            RedundancyGroup& g = m_groups[i];
            if (!g.active || !g.spec.autoCutoverOnEdacUe)
                continue;
            for (uint8_t r = 0U; r < g.replicaCount; ++r) {
                ReplicaSlot& slot = g.replicas[r];
                if ((slot.pml4Phys == pml4Phys) && (slot.role != ReplicaRole::Empty)
                    && (slot.role != ReplicaRole::Quarantined)) {
                    revokeAndRecover(g, slot, FaultReason::EdacUncorrectable, nowTick);
                    ++m_edacUeCutovers;
                    ++cutovers;
                }
            }
        }
        return cutovers;
    }

    /// @brief Evaluate one voting round for `serviceId` and quarantine any dissenting replicas.
    /// @param serviceId Target group service identifier.
    /// @param replies Submitted replies indexed by voter slot.
    /// @param nowTick Current scheduler timer tick.
    /// @return Deterministic `VoteDecision` recorded by the voter.
    VoteDecision evaluateVoteRound(
        uint32_t serviceId, const VoteDigest (&replies)[kMaxRedundancyReplicas], uint64_t nowTick) noexcept
    {
        uint8_t slotMap[kMaxRedundancyReplicas] {};
        for (uint8_t k = 0U; k < kMaxRedundancyReplicas; ++k)
            slotMap[k] = k;
        RedundancyGroup* const g = findGroupMut(serviceId);
        if ((g == nullptr) || !g->active) {
            VoteDecision invalid {};
            invalid.outcome = VoteOutcome::DivergedNoQuorum;
            return invalid;
        }
        return evaluateActiveVoteRound(serviceId, replies, slotMap, g->spec.voters, nowTick);
    }

    /// @brief Evaluate one voting round over mapped physical replica slots and quarantine dissenters.
    /// @param serviceId Target group service identifier.
    /// @param replies Submitted replies indexed by compact voter index `[0, activeCount)`.
    /// @param slotMap Mapping from compact voter index to physical replica slot in `group.replicas`.
    /// @param activeCount Number of active voters participating in this round.
    /// @param nowTick Current scheduler timer tick.
    /// @return Deterministic `VoteDecision` referencing compact voter indices.
    VoteDecision evaluateActiveVoteRound(uint32_t serviceId, const VoteDigest (&replies)[kMaxRedundancyReplicas],
        const uint8_t (&slotMap)[kMaxRedundancyReplicas], uint8_t activeCount, uint64_t nowTick) noexcept
    {
        RedundancyGroup* const g = findGroupMut(serviceId);
        if ((g == nullptr) || !g->active || (activeCount == 0U) || (activeCount > kMaxRedundancyReplicas)) {
            VoteDecision invalid {};
            invalid.outcome = VoteOutcome::DivergedNoQuorum;
            return invalid;
        }
        const VoteDecision decision
            = RedundancyVoter::evaluate(replies, activeCount, g->spec.quorum, g->spec.simplexFallback, true);
        recordMappedVoteTelemetry(*g, decision, slotMap, activeCount, nowTick);
        return decision;
    }

    /// @brief Re-arm a replaced replica strictly as a gated `HotStandby` shadow.
    /// @param serviceId Target group service identifier.
    /// @param replicaIdx Replica index in `[0, replicaCount)`.
    /// @param newTid Replacement thread identifier.
    /// @param newPml4 Replacement `PML4` physical address.
    /// @param nowTick Current scheduler timer tick.
    /// @return True when transitioned from `Quarantined` or `Restarting` back to `HotStandby`.
    bool replenishStandby(
        uint32_t serviceId, uint32_t replicaIdx, uint64_t newTid, uint64_t newPml4, uint64_t nowTick) noexcept
    {
        RedundancyGroup* const g = findGroupMut(serviceId);
        if ((g == nullptr) || !g->active || (replicaIdx >= g->replicaCount) || (newTid == 0ULL))
            return false;
        ReplicaSlot& slot = g->replicas[replicaIdx];
        if ((slot.role != ReplicaRole::Quarantined) && (slot.role != ReplicaRole::Restarting))
            return false;
        slot.tid      = newTid;
        slot.pml4Phys = newPml4;
        resetSlotTiming(slot, nowTick);
        slot.lastFault      = FaultReason::None;
        slot.outputGateOpen = false;
        slot.role           = ReplicaRole::HotStandby;
        return true;
    }

    /// @brief Count how many replicas inside `serviceId` currently hold an open output gate.
    /// @param serviceId Target group service identifier.
    /// @return Open output gate count (`<= 1` invariant for Active-Standby and Simplex modes).
    uint32_t countOpenOutputGates(uint32_t serviceId) const noexcept
    {
        const RedundancyGroup* const g = findGroup(serviceId);
        if (g == nullptr)
            return 0U;
        uint32_t open = 0U;
        for (uint8_t r = 0U; r < g->replicaCount; ++r) {
            if (g->replicas[r].outputGateOpen)
                ++open;
        }
        return open;
    }

    /// @brief Return a read-only pointer to the group configured for `serviceId`.
    /// @param serviceId Logical service identifier.
    /// @return Group pointer when present, or `nullptr`.
    const RedundancyGroup* findGroup(uint32_t serviceId) const noexcept
    {
        const int32_t idx = findGroupIndex(serviceId);
        return idx >= 0 ? &m_groups[static_cast<size_t>(idx)] : nullptr;
    }

    /// @brief Return a read-only pointer to group slot `index`.
    /// @param index Index strictly less than `MaxGroups`.
    /// @return Group pointer when active and in range, or `nullptr`.
    const RedundancyGroup* groupAt(size_t index) const noexcept
    {
        if ((index >= MaxGroups) || !m_groups[index].active)
            return nullptr;
        return &m_groups[index];
    }

    /// @brief Produce an immutable telemetry snapshot matching `SyscallNumber::RedundancyInfo`.
    /// @param activeFlags Encoded configuration flags from `RedundancyConfigParser::encodeActiveFlags`.
    /// @return Populated 80-byte `RedundancyTelemetry` snapshot.
    victorios::abi::RedundancyTelemetry telemetry(uint64_t activeFlags) const noexcept
    {
        uint64_t groups   = 0ULL;
        uint64_t actives  = 0ULL;
        uint64_t standbys = 0ULL;
        for (size_t i = 0U; i < MaxGroups; ++i) {
            if (!m_groups[i].active)
                continue;
            ++groups;
            tallyGroupReplicas(m_groups[i], actives, standbys);
        }
        return victorios::abi::RedundancyTelemetry {
            .groupCount       = groups,
            .activeReplicas   = actives,
            .standbyReplicas  = standbys,
            .votedCommits     = m_votedCommits,
            .quorumFailures   = m_quorumFailures,
            .divergences      = m_divergences,
            .failovers        = m_failovers,
            .edacUeCutovers   = m_edacUeCutovers,
            .simplexFallbacks = m_simplexFallbacks,
            .activeFlags      = activeFlags,
        };
    }

    /// @brief Copy live telemetry counters for this table into `out`.
    /// @param activeFlags Encoded configuration bitfield.
    /// @param out Destination telemetry structure.
    /// @return True always after populating `out`.
    bool copyTelemetry(uint64_t activeFlags, victorios::abi::RedundancyTelemetry& out) const noexcept
    {
        out = telemetry(activeFlags);
        return true;
    }

    /// @brief Clear every group slot and telemetry counter explicitly.
    void reset() noexcept
    {
        for (size_t i = 0U; i < MaxGroups; ++i)
            clearGroup(m_groups[i]);
        m_votedCommits     = 0ULL;
        m_quorumFailures   = 0ULL;
        m_divergences      = 0ULL;
        m_failovers        = 0ULL;
        m_edacUeCutovers   = 0ULL;
        m_simplexFallbacks = 0ULL;
    }

private:
    /// @brief Locate the array index of `serviceId`, or `-1` when absent.
    /// @param serviceId Logical service identifier.
    /// @return Matching index or `-1`.
    int32_t findGroupIndex(uint32_t serviceId) const noexcept
    {
        for (size_t i = 0U; i < MaxGroups; ++i) {
            if (m_groups[i].active && (m_groups[i].spec.serviceId == serviceId))
                return static_cast<int32_t>(i);
        }
        return -1;
    }

    /// @brief Locate the first inactive group slot, or `-1` when full.
    /// @return Free index or `-1`.
    int32_t findFreeGroupIndex() const noexcept
    {
        for (size_t i = 0U; i < MaxGroups; ++i) {
            if (!m_groups[i].active)
                return static_cast<int32_t>(i);
        }
        return -1;
    }

    /// @brief Look up a mutable group descriptor by service identifier.
    /// @param serviceId Logical service identifier.
    /// @return Mutable pointer or `nullptr`.
    // misra-cpp23-exempt: MISRA-M23-019 (constexpr-cpp23) - returns mutable group pointer for internal updates
    RedundancyGroup* findGroupMut(uint32_t serviceId) noexcept
    {
        const int32_t idx = findGroupIndex(serviceId);
        return idx >= 0 ? &m_groups[static_cast<size_t>(idx)] : nullptr;
    }

    /// @brief Assign initial role and output gate policy when attaching a replica.
    /// @param group Owning group state.
    /// @param slot Replica slot being attached.
    /// @param replicaIdx Slot index inside the group.
    static void assignInitialRole(RedundancyGroup& group, ReplicaSlot& slot, uint32_t replicaIdx) noexcept
    {
        if (replicaIdx >= group.spec.voters) {
            slot.role           = ReplicaRole::HotStandby;
            slot.outputGateOpen = false;
            return;
        }
        if (group.spec.voters == 1U) {
            const bool alreadyOpen = hasOpenGate(group);
            slot.role              = alreadyOpen ? ReplicaRole::HotStandby : ReplicaRole::ActivePrimary;
            slot.outputGateOpen    = !alreadyOpen;
            return;
        }
        slot.role           = ReplicaRole::ActiveVoter;
        slot.outputGateOpen = false;
    }

    /// @brief Check whether any replica inside `group` holds an open output gate.
    /// @param group Group state to inspect.
    /// @return True when at least one replica gate is open.
    static bool hasOpenGate(const RedundancyGroup& group) noexcept
    {
        for (uint8_t r = 0U; r < group.replicaCount; ++r) {
            if (group.replicas[r].outputGateOpen)
                return true;
        }
        return false;
    }

    /// @brief Revoke a failing replica first, then promote a standby or Simplex fallback.
    /// @param group Owning group state.
    /// @param slot Failing replica slot.
    /// @param reason Recorded fault cause.
    /// @param nowTick Current scheduler timer tick.
    void revokeAndRecover(RedundancyGroup& group, ReplicaSlot& slot, FaultReason reason, uint64_t nowTick) noexcept
    {
        const ReplicaRole prevRole = slot.role;
        // Always revoke output permission and quarantine before promoting any replacement.
        slot.outputGateOpen = false;
        slot.role           = ReplicaRole::Quarantined;
        slot.lastFault      = reason;
        ++slot.faultCount;

        if ((prevRole == ReplicaRole::ActivePrimary) || (prevRole == ReplicaRole::SimplexSafe)) {
            promoteForPrimary(group, nowTick);
            return;
        }
        if (prevRole == ReplicaRole::ActiveVoter)
            promoteForVoter(group, nowTick);
    }

    /// @brief Reset heartbeat and in-flight timing fields on `slot`.
    /// @param slot Replica slot updated in place.
    /// @param nowTick Current scheduler timer tick.
    static void resetSlotTiming(ReplicaSlot& slot, uint64_t nowTick) noexcept
    {
        slot.lastHeartbeatTick = nowTick;
        slot.inflightSinceTick = 0ULL;
        slot.lastInflightSeq   = 0ULL;
        slot.inflightActive    = false;
    }

    /// @brief Promote a healthy standby into exclusive `ActivePrimary` ownership.
    /// @param group Owning group state.
    /// @param nowTick Current scheduler timer tick.
    void promoteForPrimary(RedundancyGroup& group, uint64_t nowTick) noexcept
    {
        ReplicaSlot* const standby = findStandby(group);
        if (standby != nullptr) {
            standby->role           = ReplicaRole::ActivePrimary;
            standby->outputGateOpen = true;
            resetSlotTiming(*standby, nowTick);
            ++m_failovers;
            return;
        }
        group.inSimplexFallback = false;
    }

    /// @brief Promote a standby voter or degrade safely into Simplex fallback when quorum collapses.
    /// @param group Owning group state.
    /// @param nowTick Current scheduler timer tick.
    void promoteForVoter(RedundancyGroup& group, uint64_t nowTick) noexcept
    {
        ReplicaSlot* const standby = findStandby(group);
        if (standby != nullptr) {
            standby->role           = ReplicaRole::ActiveVoter;
            standby->outputGateOpen = false;
            resetSlotTiming(*standby, nowTick);
            ++m_failovers;
            return;
        }
        if ((countActiveVoters(group) < group.spec.quorum) && group.spec.simplexFallback)
            enterSimplexFallback(group);
    }

    /// @brief Transition one surviving voter into exclusive `SimplexSafe` mode.
    /// @param group Owning group state.
    void enterSimplexFallback(RedundancyGroup& group) noexcept
    {
        if (group.inSimplexFallback)
            return;
        for (uint8_t r = 0U; r < group.replicaCount; ++r) {
            if (group.replicas[r].role == ReplicaRole::ActiveVoter) {
                group.replicas[r].role           = ReplicaRole::SimplexSafe;
                group.replicas[r].outputGateOpen = true;
                group.inSimplexFallback          = true;
                ++m_simplexFallbacks;
                return;
            }
        }
    }

    /// @brief Locate the first healthy `HotStandby` replica inside `group`.
    /// @param group Owning group state.
    /// @return Mutable standby pointer or `nullptr`.
    // misra-cpp23-exempt: MISRA-M23-019 (constexpr-cpp23) - returns mutable standby slot for promotion
    static ReplicaSlot* findStandby(RedundancyGroup& group) noexcept
    {
        for (uint8_t r = 0U; r < group.replicaCount; ++r) {
            if (group.replicas[r].role == ReplicaRole::HotStandby)
                return &group.replicas[r];
        }
        return nullptr;
    }

    /// @brief Count currently active voting replicas inside `group`.
    /// @param group Group state to inspect.
    /// @return Active voter count.
    static uint32_t countActiveVoters(const RedundancyGroup& group) noexcept
    {
        uint32_t count = 0U;
        for (uint8_t r = 0U; r < group.replicaCount; ++r) {
            if (group.replicas[r].role == ReplicaRole::ActiveVoter)
                ++count;
        }
        return count;
    }

    /// @brief Evaluate hybrid in-flight and idle watchdogs for one active replica slot.
    /// @param group Owning group state.
    /// @param slot Replica slot inspected.
    /// @param nowTick Current scheduler timer tick.
    /// @return True when the replica expired and was revoked.
    bool evaluateReplicaWatchdog(RedundancyGroup& group, ReplicaSlot& slot, uint64_t nowTick) noexcept
    {
        const bool inflightExpired = (group.spec.inflightTimeoutTicks > 0ULL) && slot.inflightActive
            && (nowTick > slot.inflightSinceTick)
            && ((nowTick - slot.inflightSinceTick) > group.spec.inflightTimeoutTicks);
        if (inflightExpired) {
            revokeAndRecover(group, slot, FaultReason::InflightTimeout, nowTick);
            return true;
        }
        const bool idleExpired = (group.spec.heartbeatTimeoutTicks > 0ULL) && (nowTick > slot.lastHeartbeatTick)
            && ((nowTick - slot.lastHeartbeatTick) > group.spec.heartbeatTimeoutTicks);
        if (idleExpired) {
            revokeAndRecover(group, slot, FaultReason::HeartbeatTimeout, nowTick);
            return true;
        }
        return false;
    }

    /// @brief Check hybrid watchdog expiries for every active replica inside `group`.
    /// @param group Owning group state.
    /// @param nowTick Current scheduler timer tick.
    /// @param outExpiredPml4s Optional output buffer receiving expired `PML4` addresses.
    /// @param maxOut Capacity of `outExpiredPml4s`.
    /// @param outCount In/out count of written entries inside `outExpiredPml4s`.
    /// @param outExpiredReasons Optional output buffer receiving matching `FaultReason` values.
    /// @return Count of replicas revoked due to timeout.
    size_t checkGroupHeartbeats(RedundancyGroup& group, uint64_t nowTick, uint64_t* outExpiredPml4s, size_t maxOut,
        size_t& outCount, FaultReason* outExpiredReasons = nullptr) noexcept
    {
        size_t tripped = 0U;
        for (uint8_t r = 0U; r < group.replicaCount; ++r) {
            ReplicaSlot& slot = group.replicas[r];
            const bool live   = (slot.role == ReplicaRole::ActivePrimary) || (slot.role == ReplicaRole::ActiveVoter)
                || (slot.role == ReplicaRole::SimplexSafe);
            if (!live || !evaluateReplicaWatchdog(group, slot, nowTick))
                continue;
            if ((outExpiredPml4s != nullptr) && (outCount < maxOut) && (slot.pml4Phys != 0ULL)) {
                outExpiredPml4s[outCount] = slot.pml4Phys;
                if (outExpiredReasons != nullptr)
                    outExpiredReasons[outCount] = slot.lastFault;
                ++outCount;
            }
            ++tripped;
        }
        return tripped;
    }

    /// @brief Handle `SimplexFallback` cleanly for `S = 0`, `S = 1`, and `S = 2`.
    /// @param group Owning group state.
    /// @param decision Completed voter decision.
    /// @param slotMap Compact-to-physical voter slot mapping.
    /// @param activeCount Number of compact voters in this round.
    /// @param nowTick Current scheduler timer tick.
    void recordSimplexFallback(RedundancyGroup& group, const VoteDecision& decision,
        const uint8_t (&slotMap)[kMaxRedundancyReplicas], uint8_t activeCount, uint64_t nowTick) noexcept
    {
        ReplicaSlot* const standby = findStandby(group);
        const uint8_t keepSlot     = ((standby == nullptr) && (decision.winningIndex < activeCount))
            ? slotMap[decision.winningIndex]
            : static_cast<uint8_t>(kMaxRedundancyReplicas);
        for (uint8_t k = 0U; k < activeCount; ++k) {
            const uint8_t r = slotMap[k];
            if (((static_cast<unsigned int>(decision.dissentingMask) & (1U << static_cast<unsigned int>(k))) == 0U)
                || (r >= group.replicaCount) || (r == keepSlot)) {
                continue;
            }
            ++m_divergences;
            group.replicas[r].outputGateOpen = false;
            group.replicas[r].role           = ReplicaRole::Quarantined;
            group.replicas[r].lastFault      = FaultReason::VoteDivergence;
            ++group.replicas[r].faultCount;
        }
        const bool validKeep = (keepSlot < group.replicaCount) && (group.replicas[keepSlot].role != ReplicaRole::Empty);
        ReplicaSlot* const survivor
            = (standby != nullptr) ? standby : (validKeep ? &group.replicas[keepSlot] : nullptr);
        if (survivor == nullptr)
            return;
        if (standby != nullptr) {
            resetSlotTiming(*standby, nowTick);
            ++m_failovers;
        }
        survivor->role           = ReplicaRole::SimplexSafe;
        survivor->outputGateOpen = true;
        group.inSimplexFallback  = true;
        ++m_simplexFallbacks;
    }

    /// @brief Record voting telemetry and quarantine every dissenting mapped replica slot.
    /// @param group Owning group state.
    /// @param decision Completed voter decision.
    /// @param slotMap Mapping from compact voter index to physical slot index.
    /// @param activeCount Number of compact voters in this round.
    /// @param nowTick Current scheduler timer tick.
    void recordMappedVoteTelemetry(RedundancyGroup& group, const VoteDecision& decision,
        const uint8_t (&slotMap)[kMaxRedundancyReplicas], uint8_t activeCount, uint64_t nowTick) noexcept
    {
        if (decision.outcome == VoteOutcome::Committed)
            ++m_votedCommits;
        else if (decision.outcome == VoteOutcome::DivergedNoQuorum)
            ++m_quorumFailures;
        else if (decision.outcome == VoteOutcome::SimplexFallback) {
            recordSimplexFallback(group, decision, slotMap, activeCount, nowTick);
            return;
        } else {
            return;
        }
        for (uint8_t k = 0U; k < activeCount; ++k) {
            const uint8_t r = slotMap[k];
            if (((static_cast<unsigned int>(decision.dissentingMask) & (1U << static_cast<unsigned int>(k))) == 0U)
                || (r >= group.replicaCount)) {
                continue;
            }
            ++m_divergences;
            if ((group.replicas[r].role != ReplicaRole::Empty) && (group.replicas[r].role != ReplicaRole::Quarantined))
                revokeAndRecover(group, group.replicas[r], FaultReason::VoteDivergence, nowTick);
        }
    }

    /// @brief Add one group's active and standby counts into telemetry accumulators.
    /// @param group Active group descriptor.
    /// @param actives Accumulated active replica count.
    /// @param standbys Accumulated standby replica count.
    static void tallyGroupReplicas(const RedundancyGroup& group, uint64_t& actives, uint64_t& standbys) noexcept
    {
        for (uint8_t r = 0U; r < group.replicaCount; ++r) {
            const ReplicaRole role = group.replicas[r].role;
            if ((role == ReplicaRole::ActivePrimary) || (role == ReplicaRole::ActiveVoter)
                || (role == ReplicaRole::SimplexSafe)) {
                ++actives;
            } else if (role == ReplicaRole::HotStandby) {
                ++standbys;
            } else {
                // Empty, Quarantined, or Restarting slot.
            }
        }
    }

    /// @brief Reset every field of `group` explicitly without synthesised assignment.
    /// @param group Group descriptor to clear.
    static void clearGroup(RedundancyGroup& group) noexcept
    {
        group.spec.clear();
        for (size_t r = 0U; r < kMaxRedundancyReplicas; ++r) {
            ReplicaSlot& s  = group.replicas[r];
            s.replicaId     = 0U;
            s.tid           = 0ULL;
            s.pml4Phys      = 0ULL;
            s.cpuAffinity   = 0U;
            s.outputCapSlot = 0U;
            resetSlotTiming(s, 0ULL);
            s.faultCount     = 0U;
            s.role           = ReplicaRole::Empty;
            s.lastFault      = FaultReason::None;
            s.outputGateOpen = false;
        }
        group.replicaCount      = 0U;
        group.inSimplexFallback = false;
        group.active            = false;
    }

    /// @brief Fixed array of managed redundancy groups.
    RedundancyGroup m_groups[MaxGroups] {};
    /// @brief Cumulative voting rounds committed with quorum.
    uint64_t m_votedCommits { 0ULL };
    /// @brief Cumulative voting rounds failing to reach quorum.
    uint64_t m_quorumFailures { 0ULL };
    /// @brief Cumulative dissenting replica divergences observed.
    uint64_t m_divergences { 0ULL };
    /// @brief Cumulative hot-standby promotions completed.
    uint64_t m_failovers { 0ULL };
    /// @brief Cumulative cutovers triggered by uncorrectable `EDAC` errors.
    uint64_t m_edacUeCutovers { 0ULL };
    /// @brief Cumulative Simplex safe fallback transitions completed.
    uint64_t m_simplexFallbacks { 0ULL };
};

} // namespace victorios::sys
