#pragma once

#include "victorios/crypto/Blake3SipHash.hpp"
#include "victorios/sys/ServiceGraph.hpp"

#include <stddef.h>
#include <stdint.h>

/// @brief Hierarchical service supervision engine, standby cutover, and atomic hashed generations.
namespace victorios::sys {

/// @brief Maximum immutable generation snapshots retained for atomic rollback.
inline constexpr size_t kMaxGenerations = 4U;
/// @brief Maximum exponential shift applied to service restart backoff.
inline constexpr uint32_t kSvcMaxBackoffShift = 4U;
/// @brief Default reverse-topological shutdown grace period in scheduler ticks (`500 ms` at `100 Hz`).
inline constexpr uint64_t kSvcDefaultGraceTicks = 50ULL;

/// @brief Runtime lifecycle state of one supervised userspace service.
/// @satisfies VICTORIOS-SVC-002-01
enum class ManagedServiceState : uint8_t {
    /// @brief Service is stopped or awaiting startup.
    Stopped = 0U,
    /// @brief Service spawned and awaits readiness completion.
    Starting = 1U,
    /// @brief Service signalled readiness and runs normally.
    Ready = 2U,
    /// @brief Service exited abnormally and awaits backoff timer expiry.
    Restarting = 3U,
    /// @brief Service received graceful stop signal and awaits exit or grace timeout.
    Draining = 4U,
    /// @brief Service failed over to its warm standby replica.
    StandbyFailover = 5U,
    /// @brief Service exhausted its restart budget and stays isolated.
    Failed = 6U
};

/// @brief Supervisor action emitted to the `svc.elf` runtime execution bridge.
/// @satisfies VICTORIOS-SVC-002-01
enum class SupervisorActionKind : uint8_t {
    /// @brief No runtime action needed.
    None = 0U,
    /// @brief Spawn or respawn the primary service instance.
    SpawnPrimary = 1U,
    /// @brief Promote warm standby replica and replenish standby slot.
    CutoverStandby = 2U,
    /// @brief Stop a service cleanly or force-kill after grace expiry.
    StopService = 3U,
    /// @brief Roll back the active generation after a critical service failure.
    RollbackGeneration = 4U,
    /// @brief Launch emergency root recovery shell when no rollback generation exists.
    EmergencyShell = 5U
};

/// @brief Compact projected service descriptor captured atomically in each generation snapshot.
/// @satisfies VICTORIOS-SVC-002-02
struct GenerationServiceEntry {
    /// @brief Null-terminated service identifier.
    char name[kMaxManifestNameLen] {};
    /// @brief Parent supervisor index (`kRootSupervisorIdx` for root).
    uint8_t parentIdx { kRootSupervisorIdx };
    /// @brief Bitmask of dependency services that must reach `Ready` first.
    uint32_t depMask { 0U };
    /// @brief Resilience tier governing restart or standby behaviour.
    ServiceTier tier { ServiceTier::Supervised };
    /// @brief Failure impact classification.
    ServiceCriticality criticality { ServiceCriticality::Important };
    /// @brief Supervision tree strategy applied to children of this node.
    SupervisionStrategy strategy { SupervisionStrategy::OneForOne };
    /// @brief Startup readiness protocol mode.
    ServiceReadinessMode readinessMode { ServiceReadinessMode::NotifyFd };
    /// @brief Startup readiness timeout in `ms`.
    uint32_t readinessTimeoutMs { 5000U };
    /// @brief Standard I/O routing mode.
    ServiceStdioMode stdioMode { ServiceStdioMode::RingBuffer };
    /// @brief Maximum abnormal restarts permitted before latching `Failed`.
    uint32_t maxRestarts { 3U };
    /// @brief Base restart backoff delay in `ms`.
    uint32_t baseBackoffMs { 200U };
    /// @brief Zero-based rank in topological startup order.
    uint8_t startRank { 0U };
};

/// @brief Immutable `BLAKE3`-hashed generation snapshot supporting atomic rollback.
/// @satisfies VICTORIOS-SVC-002-02
struct ServiceGenerationSnapshot {
    /// @brief Monotonic operator-assigned generation identifier.
    uint32_t generationId { 0U };
    /// @brief `BLAKE3` digest over manifests, digests, capabilities, and topology.
    uint8_t digest[victorios::crypto::kBlake3OutBytes] {};
    /// @brief Projected service descriptors frozen in this generation.
    GenerationServiceEntry entries[kMaxServices] {};
    /// @brief Topological start order frozen in this generation.
    uint8_t startOrder[kMaxServices] {};
    /// @brief Reverse-topological shutdown order frozen in this generation.
    uint8_t shutdownOrder[kMaxServices] {};
    /// @brief Count of services in this generation.
    size_t serviceCount { 0U };
    /// @brief True when this slot holds a committed generation.
    bool committed { false };
    /// @brief True once all critical services in this generation reached `Ready`.
    bool knownGood { false };
};

/// @brief Live runtime tracking state for one supervised userspace service slot.
/// @satisfies VICTORIOS-SVC-002-01
struct ServiceRuntimeSlot {
    /// @brief Current lifecycle state.
    ManagedServiceState state { ManagedServiceState::Stopped };
    /// @brief Active primary process identifier, or zero when stopped.
    uint64_t primaryPid { 0ULL };
    /// @brief Active warm standby process identifier for `ServiceTier::Standby`.
    uint64_t standbyPid { 0ULL };
    /// @brief True when warm standby replica is alive and ready for cutover.
    bool standbyReady { false };
    /// @brief Cumulative abnormal restarts consumed in the current generation.
    uint32_t restartCount { 0U };
    /// @brief Scheduler tick when the latest spawn started.
    uint64_t startTick { 0ULL };
    /// @brief Earliest scheduler tick permitting the next restart.
    uint64_t nextRestartTick { 0ULL };
    /// @brief Scheduler tick after which a draining service requires `SIGKILL`.
    uint64_t drainDeadlineTick { 0ULL };
    /// @brief Most recent recorded process exit status.
    int64_t lastExitCode { 0LL };
};

/// @brief Bounded hierarchical service supervisor with standby cutover and atomic generations.
/// @satisfies VICTORIOS-SVC-002-01
class ServiceSupervisor {
public:
    /// @brief Construct an empty supervisor with zero committed generations.
    constexpr ServiceSupervisor() noexcept = default;

    /// @brief Reset all generations, runtime slots, and emergency-shell flags.
    /// @satisfies VICTORIOS-SVC-002-02
    void reset() noexcept
    {
        for (size_t i = 0U; i < kMaxGenerations; ++i) {
            m_generations[i].generationId = 0U;
            m_generations[i].serviceCount = 0U;
            m_generations[i].committed    = false;
            m_generations[i].knownGood    = false;
        }
        m_genCount       = 0U;
        m_activeGenSlot  = 0U;
        m_emergencyShell = false;
        m_rollbackCount  = 0U;
        resetRuntimeSlots();
    }

    /// @brief Compute a deterministic `BLAKE3` digest over a resolved `ServiceGraph`.
    /// @param graph Validated and resolved service graph.
    /// @param outDigest Output buffer receiving `32` digest bytes.
    /// @return True when `graph` was resolved and hashed cleanly.
    /// @satisfies VICTORIOS-SVC-002-02
    static bool computeGenerationDigest(
        const ServiceGraph& graph, uint8_t outDigest[victorios::crypto::kBlake3OutBytes]) noexcept
    {
        if (!graph.isResolved() || (outDigest == nullptr)) {
            return false;
        }
        victorios::crypto::Blake3Hasher hasher;
        hasher.init();
        const size_t count = graph.serviceCount();
        for (size_t pos = 0U; (pos < kMaxServices) && (pos < count); ++pos) {
            const size_t idx           = static_cast<size_t>(graph.startOrderAt(pos));
            const ServiceManifest& svc = graph.serviceAt(idx);
            hashManifestFields(hasher, svc, graph.parentOf(idx), graph.dependencyMaskOf(idx));
        }
        hasher.finalize(outDigest);
        return true;
    }

    /// @brief Commit a validated `ServiceGraph` atomically as a new active generation.
    /// @param graph Validated and resolved service graph.
    /// @param generationId Strictly positive operator generation number.
    /// @param outDigest Optional output buffer receiving the committed `BLAKE3` digest.
    /// @return True when committed atomically; leaves prior state untouched on failure.
    /// @satisfies VICTORIOS-SVC-002-02
    bool commitGeneration(const ServiceGraph& graph, uint32_t generationId,
        uint8_t outDigest[victorios::crypto::kBlake3OutBytes] = nullptr) noexcept
    {
        if (!graph.isResolved() || (generationId == 0U)) {
            return false;
        }
        uint8_t digest[victorios::crypto::kBlake3OutBytes] {};
        if (!computeGenerationDigest(graph, digest)) {
            return false;
        }
        const size_t targetSlot = allocateNextGenerationSlot();
        populateSnapshot(graph, generationId, digest, targetSlot);
        m_activeGenSlot  = targetSlot;
        m_emergencyShell = false;
        resetRuntimeSlots();
        if (outDigest != nullptr) {
            for (size_t i = 0U; i < victorios::crypto::kBlake3OutBytes; ++i) {
                outDigest[i] = digest[i];
            }
        }
        return true;
    }

    /// @brief Promote the active generation to `knownGood` once all critical services are `Ready`.
    /// @return True when active generation met all critical readiness criteria.
    /// @satisfies VICTORIOS-SVC-002-02
    bool markActiveGenerationGood() noexcept
    {
        if (!hasActiveGeneration()) {
            return false;
        }
        ServiceGenerationSnapshot& active = m_generations[m_activeGenSlot];
        for (size_t i = 0U; (i < kMaxServices) && (i < active.serviceCount); ++i) {
            if ((active.entries[i].criticality == ServiceCriticality::Critical)
                && (m_slots[i].state != ManagedServiceState::Ready)) {
                return false;
            }
        }
        active.knownGood = true;
        return true;
    }

    /// @brief Roll back to the most recent older committed generation, or latch emergency shell.
    /// @return True when rolled back to an older generation; false when emergency shell is needed.
    /// @satisfies VICTORIOS-SVC-002-02
    bool rollbackGeneration() noexcept
    {
        if (!hasActiveGeneration() || (m_activeGenSlot == 0U)) {
            m_emergencyShell = true;
            return false;
        }
        const size_t prior = findRollbackTarget();
        if (prior >= m_activeGenSlot) {
            m_emergencyShell = true;
            return false;
        }
        m_generations[m_activeGenSlot].committed = false;
        m_activeGenSlot                          = prior;
        ++m_rollbackCount;
        resetRuntimeSlots();
        return true;
    }

    /// @brief Transition service `idx` into `Starting` (or `Ready` for `Immediate` readiness).
    /// @param idx Service index in the active generation.
    /// @param primaryPid Non-zero process identifier assigned by `posix.elf`.
    /// @param nowTick Current monotonic scheduler tick.
    /// @return True when dependencies were `Ready`, backoff elapsed, and start succeeded.
    /// @satisfies VICTORIOS-SVC-002-01
    bool requestStart(size_t idx, uint64_t primaryPid, uint64_t nowTick) noexcept
    {
        if (!isValidIndex(idx) || (primaryPid == 0ULL)) {
            return false;
        }
        const ServiceRuntimeSlot& slot = m_slots[idx];
        if ((slot.state != ManagedServiceState::Stopped) && (slot.state != ManagedServiceState::Restarting)) {
            return false;
        }
        if ((slot.state == ManagedServiceState::Restarting) && (nowTick < slot.nextRestartTick)) {
            return false;
        }
        const GenerationServiceEntry& entry = activeSnapshot().entries[idx];
        if ((readyServiceMask() & entry.depMask) != entry.depMask) {
            return false;
        }
        const ManagedServiceState nextState = (entry.readinessMode == ServiceReadinessMode::Immediate)
            ? ManagedServiceState::Ready
            : ManagedServiceState::Starting;
        m_slots[idx].primaryPid             = primaryPid;
        m_slots[idx].startTick              = nowTick;
        m_slots[idx].state                  = nextState;
        return true;
    }

    /// @brief Schedule an explicit operator restart for service `idx`, clearing active PIDs.
    /// @param idx Service index in the active generation.
    /// @param nowTick Current monotonic scheduler tick.
    /// @return True when `idx` was valid and transitioned to `Restarting` with immediate eligibility.
    /// @satisfies VICTORIOS-SVC-002-01
    bool requestRestart(size_t idx, uint64_t nowTick) noexcept
    {
        if (!isValidIndex(idx)) {
            return false;
        }
        ServiceRuntimeSlot& slot = m_slots[idx];
        if ((slot.state == ManagedServiceState::Stopped) || (slot.state == ManagedServiceState::Failed)) {
            slot.restartCount = 0U;
        }
        slot.primaryPid      = 0ULL;
        slot.standbyPid      = 0ULL;
        slot.standbyReady    = false;
        slot.nextRestartTick = nowTick;
        slot.state           = ManagedServiceState::Restarting;
        return true;
    }

    /// @brief Register a warm standby replica process for a `ServiceTier::Standby` service.
    /// @param idx Service index in the active generation.
    /// @param standbyPid Non-zero process identifier of the warm standby replica.
    /// @return True when standby replica registered cleanly.
    /// @satisfies VICTORIOS-SVC-002-01
    bool registerStandbyReplica(size_t idx, uint64_t standbyPid) noexcept
    {
        if (!isValidIndex(idx) || (standbyPid == 0ULL)) {
            return false;
        }
        if (activeSnapshot().entries[idx].tier != ServiceTier::Standby) {
            return false;
        }
        m_slots[idx].standbyPid   = standbyPid;
        m_slots[idx].standbyReady = true;
        return true;
    }

    /// @brief Mark a `Starting` service as `Ready` upon readiness pipe or socket bind signal.
    /// @param idx Service index in the active generation.
    /// @return True when transitioned from `Starting` to `Ready`.
    bool markReady(size_t idx) noexcept
    {
        if (!isValidIndex(idx) || (m_slots[idx].state != ManagedServiceState::Starting)) {
            return false;
        }
        m_slots[idx].state = ManagedServiceState::Ready;
        return true;
    }

    /// @brief Check whether a `Starting` service exceeded its startup readiness timeout.
    /// @param idx Service index in the active generation.
    /// @param nowTick Current monotonic scheduler tick.
    /// @param timerHz Scheduler tick frequency in `Hz` (for example, `100`).
    /// @return True when startup deadline expired.
    constexpr bool hasReadinessTimedOut(size_t idx, uint64_t nowTick, uint64_t timerHz) const noexcept
    {
        if (!isValidIndex(idx) || (m_slots[idx].state != ManagedServiceState::Starting) || (timerHz == 0ULL)
            || (nowTick < m_slots[idx].startTick)) {
            return false;
        }
        const uint64_t timeoutTicks = msToTicks(activeSnapshot().entries[idx].readinessTimeoutMs, timerHz);
        return (nowTick - m_slots[idx].startTick) > timeoutTicks;
    }

    /// @brief Record service exit, apply standby cutover, tree escalation, or critical rollback.
    /// @param idx Service index in the active generation.
    /// @param exitCode Process exit status (`0` denotes clean termination).
    /// @param nowTick Current monotonic scheduler tick.
    /// @param timerHz Scheduler tick frequency in `Hz`.
    /// @param outAction Resulting action requested from the execution bridge.
    /// @return True when `idx` was valid and transition completed.
    /// @satisfies VICTORIOS-SVC-002-01
    bool recordExit(
        size_t idx, int64_t exitCode, uint64_t nowTick, uint64_t timerHz, SupervisorActionKind& outAction) noexcept
    {
        outAction = SupervisorActionKind::None;
        if (!isValidIndex(idx)) {
            return false;
        }
        ServiceRuntimeSlot& slot = m_slots[idx];
        if ((slot.state != ManagedServiceState::Starting) && (slot.state != ManagedServiceState::Ready)
            && (slot.state != ManagedServiceState::StandbyFailover)) {
            return false;
        }
        const GenerationServiceEntry& entry = activeSnapshot().entries[idx];
        slot.lastExitCode                   = exitCode;
        if (exitCode == 0LL) {
            return handleCleanExit(entry, slot);
        }
        if ((entry.tier == ServiceTier::Standby) && slot.standbyReady && (slot.standbyPid != 0ULL)) {
            return handleStandbyCutover(slot, nowTick, outAction);
        }
        return handleAbnormalExit(idx, nowTick, timerHz, outAction);
    }

    /// @brief Initiate graceful reverse-topological draining (`SIGTERM` + bounded grace window).
    /// @param idx Service index in the active generation.
    /// @param nowTick Current monotonic scheduler tick.
    /// @param graceTicks Maximum ticks before `SIGKILL` escalation.
    /// @return True when service entered `Draining`.
    /// @satisfies VICTORIOS-SVC-002-01
    bool beginDraining(size_t idx, uint64_t nowTick, uint64_t graceTicks = kSvcDefaultGraceTicks) noexcept
    {
        if (!isValidIndex(idx)) {
            return false;
        }
        const ManagedServiceState st = m_slots[idx].state;
        if ((st != ManagedServiceState::Starting) && (st != ManagedServiceState::Ready)
            && (st != ManagedServiceState::StandbyFailover)) {
            return false;
        }
        m_slots[idx].state             = ManagedServiceState::Draining;
        m_slots[idx].drainDeadlineTick = (nowTick <= (UINT64_MAX - graceTicks)) ? (nowTick + graceTicks) : UINT64_MAX;
        return true;
    }

    /// @brief Complete draining once the process exits or its grace deadline expires.
    /// @param idx Service index in the active generation.
    /// @param nowTick Current monotonic scheduler tick.
    /// @param exitedCleanly True when the process already terminated cleanly.
    /// @param outForceKill Output flag set true when caller must send `SIGKILL`.
    /// @return True when service transitioned to `Stopped`.
    bool completeDrain(size_t idx, uint64_t nowTick, bool exitedCleanly, bool& outForceKill) noexcept
    {
        outForceKill = false;
        if (!isValidIndex(idx) || (m_slots[idx].state != ManagedServiceState::Draining)) {
            return false;
        }
        if (!exitedCleanly && (nowTick < m_slots[idx].drainDeadlineTick)) {
            return false;
        }
        outForceKill              = !exitedCleanly;
        m_slots[idx].primaryPid   = 0ULL;
        m_slots[idx].standbyPid   = 0ULL;
        m_slots[idx].standbyReady = false;
        m_slots[idx].state        = ManagedServiceState::Stopped;
        return true;
    }

    /// @brief Return true when a `Restarting` service passed its backoff deadline.
    /// @param idx Service index. @param nowTick Current tick. @return True when eligible to respawn.
    constexpr bool canRestartNow(size_t idx, uint64_t nowTick) const noexcept
    {
        return isValidIndex(idx) && (m_slots[idx].state == ManagedServiceState::Restarting)
            && (nowTick >= m_slots[idx].nextRestartTick);
    }

    /// @brief Return true when an active generation is committed.
    /// @return Generation presence flag.
    constexpr bool hasActiveGeneration() const noexcept
    {
        return (m_genCount > 0U) && m_generations[m_activeGenSlot].committed;
    }

    /// @brief Return true when critical failure exhausted rollback history and requires emergency shell.
    /// @return Emergency shell flag.
    constexpr bool emergencyShellRequired() const noexcept
    {
        return m_emergencyShell;
    }

    /// @brief Return count of retained committed generations (`[0, kMaxGenerations]`).
    /// @return Generation count.
    constexpr size_t generationCount() const noexcept
    {
        return m_genCount;
    }

    /// @brief Return cumulative count of automatic or manual generation rollbacks.
    /// @return Rollback counter.
    constexpr uint32_t rollbackCount() const noexcept
    {
        return m_rollbackCount;
    }

    /// @brief Return read-only reference to the active generation snapshot.
    /// @return Active `ServiceGenerationSnapshot`.
    constexpr const ServiceGenerationSnapshot& activeSnapshot() const noexcept
    {
        return m_generations[m_activeGenSlot];
    }

    /// @brief Return read-only reference to runtime slot `idx`.
    /// @param idx Valid service index (`idx < activeSnapshot().serviceCount`).
    /// @return Const reference to `ServiceRuntimeSlot`.
    constexpr const ServiceRuntimeSlot& slotAt(size_t idx) const noexcept
    {
        return m_slots[idx];
    }

private:
    /// @brief Convert milliseconds to scheduler ticks rounding up (`>= 1` tick) without overflow.
    /// @param ms Duration in `ms`. @param timerHz Frequency in `Hz`. @return Tick count.
    static constexpr uint64_t msToTicks(uint32_t ms, uint64_t timerHz) noexcept
    {
        static constexpr uint64_t kMaxTimerHz = 1000000000ULL;

        const uint64_t safeHz = (timerHz == 0ULL) ? 100ULL : ((timerHz > kMaxTimerHz) ? kMaxTimerHz : timerHz);
        const uint64_t prod   = static_cast<uint64_t>(ms) * safeHz;
        const uint64_t ticks  = (prod + 999ULL) / 1000ULL;
        return (ticks == 0ULL) ? 1ULL : ticks;
    }

    /// @brief Feed one length-prefixed null-terminated string into a `BLAKE3` hasher.
    /// @tparam N Static capacity of `text`. @param hasher Active `BLAKE3` hasher. @param text Null-terminated buffer.
    template <size_t N>
    static void hashBoundedString(victorios::crypto::Blake3Hasher& hasher, const char (&text)[N]) noexcept
    {
        uint8_t bytes[N] {};
        size_t len = 0U;
        while ((len < N) && (text[len] != '\0')) {
            bytes[len] = static_cast<uint8_t>(text[len]);
            ++len;
        }
        const uint8_t lenTag = static_cast<uint8_t>(len & 0xFFU);
        hasher.update(victorios::types::Span<const uint8_t>(&lenTag, 1U));
        if (len > 0U) {
            hasher.update(victorios::types::Span<const uint8_t>(bytes, len));
        }
    }

    /// @brief Feed one service manifest's immutable fields into a `BLAKE3` hasher.
    /// @param hasher Active `BLAKE3` hasher. @param svc Manifest. @param parentIdx Parent index. @param depMask Dep
    /// mask.
    static void hashManifestFields(victorios::crypto::Blake3Hasher& hasher, const ServiceManifest& svc,
        uint8_t parentIdx, uint32_t depMask) noexcept
    {
        hashBoundedString(hasher, svc.base.name);
        hashBoundedString(hasher, svc.binaryPath);
        if (svc.hasDigest) {
            hasher.update(victorios::types::Span<const uint8_t>(svc.binaryDigest, kServiceDigestBytes));
        }
        const uint8_t meta[12] {
            static_cast<uint8_t>(svc.tier),
            static_cast<uint8_t>(svc.criticality),
            static_cast<uint8_t>(svc.strategy),
            static_cast<uint8_t>(svc.readinessMode),
            static_cast<uint8_t>(svc.stdioMode),
            static_cast<uint8_t>(svc.hasDigest ? 1U : 0U),
            parentIdx,
            static_cast<uint8_t>(svc.maxRestarts & 0xFFU),
            static_cast<uint8_t>(depMask & 0xFFU),
            static_cast<uint8_t>((depMask >> 8U) & 0xFFU),
            static_cast<uint8_t>((depMask >> 16U) & 0xFFU),
            static_cast<uint8_t>((depMask >> 24U) & 0xFFU),
        };
        hasher.update(victorios::types::Span<const uint8_t>(meta, sizeof(meta)));
    }

    /// @brief Return true when `idx` lies within the active generation's service count.
    /// @param idx Candidate service index. @return True when valid.
    constexpr bool isValidIndex(size_t idx) const noexcept
    {
        return hasActiveGeneration() && (idx < m_generations[m_activeGenSlot].serviceCount);
    }

    /// @brief Reset all live runtime service slots to `Stopped`.
    void resetRuntimeSlots() noexcept
    {
        for (size_t i = 0U; i < kMaxServices; ++i) {
            m_slots[i].state             = ManagedServiceState::Stopped;
            m_slots[i].primaryPid        = 0ULL;
            m_slots[i].standbyPid        = 0ULL;
            m_slots[i].standbyReady      = false;
            m_slots[i].restartCount      = 0U;
            m_slots[i].startTick         = 0ULL;
            m_slots[i].nextRestartTick   = 0ULL;
            m_slots[i].drainDeadlineTick = 0ULL;
            m_slots[i].lastExitCode      = 0LL;
        }
    }

    /// @brief Allocate the next generation history slot, discarding rolled-back tail or oldest entry.
    /// @return Destination slot index in `[0, kMaxGenerations)`.
    size_t allocateNextGenerationSlot() noexcept
    {
        if (hasActiveGeneration() && ((m_activeGenSlot + 1U) < m_genCount)) {
            for (size_t i = m_activeGenSlot + 1U; i < m_genCount; ++i) {
                m_generations[i].generationId = 0U;
                m_generations[i].serviceCount = 0U;
                m_generations[i].committed    = false;
                m_generations[i].knownGood    = false;
            }
            m_genCount = m_activeGenSlot + 1U;
        }
        if (m_genCount < kMaxGenerations) {
            return m_genCount++;
        }
        for (size_t i = 1U; i < kMaxGenerations; ++i) {
            m_generations[i - 1U] = m_generations[i];
        }
        return kMaxGenerations - 1U;
    }

    /// @brief Copy projected service descriptors and schedules from `graph` into `m_generations[slot]`.
    /// @param graph Resolved service graph. @param generationId Generation ID. @param digest `BLAKE3` digest. @param
    /// slot Target slot index.
    void populateSnapshot(const ServiceGraph& graph, uint32_t generationId,
        const uint8_t digest[victorios::crypto::kBlake3OutBytes], size_t slot) noexcept
    {
        m_generations[slot].generationId = generationId;
        const size_t count               = graph.serviceCount();
        for (size_t i = 0U; i < victorios::crypto::kBlake3OutBytes; ++i) {
            m_generations[slot].digest[i] = digest[i];
        }
        for (size_t i = 0U; (i < kMaxServices) && (i < count); ++i) {
            const ServiceManifest& svc = graph.serviceAt(i);
            for (size_t k = 0U; k < kMaxManifestNameLen; ++k) {
                m_generations[slot].entries[i].name[k] = svc.base.name[k];
                if (svc.base.name[k] == '\0') {
                    break;
                }
            }
            m_generations[slot].entries[i].parentIdx          = graph.parentOf(i);
            m_generations[slot].entries[i].depMask            = graph.dependencyMaskOf(i);
            m_generations[slot].entries[i].tier               = svc.tier;
            m_generations[slot].entries[i].criticality        = svc.criticality;
            m_generations[slot].entries[i].strategy           = svc.strategy;
            m_generations[slot].entries[i].readinessMode      = svc.readinessMode;
            m_generations[slot].entries[i].readinessTimeoutMs = svc.readinessTimeoutMs;
            m_generations[slot].entries[i].stdioMode          = svc.stdioMode;
            m_generations[slot].entries[i].maxRestarts        = svc.maxRestarts;
            m_generations[slot].entries[i].baseBackoffMs      = svc.baseBackoffMs;
            m_generations[slot].startOrder[i]                 = graph.startOrderAt(i);
            m_generations[slot].shutdownOrder[i]              = graph.shutdownOrderAt(i);
        }
        for (size_t rank = 0U; (rank < kMaxServices) && (rank < count); ++rank) {
            const size_t svcIdx = static_cast<size_t>(graph.startOrderAt(rank));
            if (svcIdx < kMaxServices) {
                m_generations[slot].entries[svcIdx].startRank = static_cast<uint8_t>(rank);
            }
        }
        m_generations[slot].serviceCount = count;
        m_generations[slot].committed    = true;
        m_generations[slot].knownGood    = false;
    }

    /// @brief Locate the most recent older generation slot preferring `knownGood` snapshots.
    /// @return Target slot index (`< m_activeGenSlot`), or `m_activeGenSlot` when none exists.
    size_t findRollbackTarget() const noexcept
    {
        size_t fallback = m_activeGenSlot;
        for (size_t step = 1U; step <= m_activeGenSlot; ++step) {
            const size_t cand = m_activeGenSlot - step;
            if (!m_generations[cand].committed) {
                continue;
            }
            if (m_generations[cand].knownGood) {
                return cand;
            }
            if (fallback == m_activeGenSlot) {
                fallback = cand;
            }
        }
        return fallback;
    }

    /// @brief Compute bitmask of all services currently in `Ready` state.
    /// @return 32-bit readiness mask.
    constexpr uint32_t readyServiceMask() const noexcept
    {
        uint32_t mask      = 0U;
        const size_t count = activeSnapshot().serviceCount;
        for (size_t i = 0U; (i < kMaxServices) && (i < count); ++i) {
            if (m_slots[i].state == ManagedServiceState::Ready) {
                mask |= (1U << static_cast<unsigned int>(i));
            }
        }
        return mask;
    }

    /// @brief Handle clean process exit (`exitCode == 0`).
    /// @param entry Frozen service descriptor. @param slot Mutable runtime slot. @return Always true.
    static bool handleCleanExit(const GenerationServiceEntry& entry, ServiceRuntimeSlot& slot) noexcept
    {
        slot.primaryPid = 0ULL;
        if (entry.tier == ServiceTier::Oneshot) {
            slot.state = ManagedServiceState::Ready;
        } else {
            slot.standbyPid   = 0ULL;
            slot.standbyReady = false;
            slot.state        = ManagedServiceState::Stopped;
        }
        return true;
    }

    /// @brief Promote a warm standby replica immediately after primary failure.
    /// @param slot Mutable runtime slot. @param nowTick Current tick. @param outAction Output action.
    /// @return Always true.
    static bool handleStandbyCutover(
        ServiceRuntimeSlot& slot, uint64_t nowTick, SupervisorActionKind& outAction) noexcept
    {
        slot.primaryPid   = slot.standbyPid;
        slot.standbyPid   = 0ULL;
        slot.standbyReady = false;
        slot.startTick    = nowTick;
        slot.state        = ManagedServiceState::Ready;
        outAction         = SupervisorActionKind::CutoverStandby;
        return true;
    }

    /// @brief Apply bounded restart backoff, tree escalation, or critical generation rollback.
    /// @param idx Faulted service index. @param nowTick Current tick. @param timerHz Tick rate. @param outAction
    /// Action.
    /// @return Always true.
    bool handleAbnormalExit(size_t idx, uint64_t nowTick, uint64_t timerHz, SupervisorActionKind& outAction) noexcept
    {
        const GenerationServiceEntry& entry = activeSnapshot().entries[idx];
        ServiceRuntimeSlot& slot            = m_slots[idx];
        slot.primaryPid                     = 0ULL;
        if (slot.restartCount >= entry.maxRestarts) {
            slot.state = ManagedServiceState::Failed;
            pauseDependents(idx);
            if (entry.criticality == ServiceCriticality::Critical) {
                outAction = rollbackGeneration() ? SupervisorActionKind::RollbackGeneration
                                                 : SupervisorActionKind::EmergencyShell;
            }
            return true;
        }
        scheduleRestartWithBackoff(entry, slot, nowTick, timerHz);
        applyTreeEscalation(idx, nowTick, timerHz);
        outAction = SupervisorActionKind::SpawnPrimary;
        return true;
    }

    /// @brief Compute exponential backoff tick deadline and transition slot into `Restarting`.
    /// @param entry Frozen service descriptor. @param slot Mutable runtime slot. @param nowTick Current tick. @param
    /// timerHz Tick rate.
    static void scheduleRestartWithBackoff(
        const GenerationServiceEntry& entry, ServiceRuntimeSlot& slot, uint64_t nowTick, uint64_t timerHz) noexcept
    {
        const uint32_t shift     = (slot.restartCount < kSvcMaxBackoffShift) ? slot.restartCount : kSvcMaxBackoffShift;
        const uint64_t baseTicks = msToTicks(entry.baseBackoffMs, timerHz);
        const uint64_t backoff   = baseTicks << shift;
        slot.nextRestartTick     = (nowTick <= (UINT64_MAX - backoff)) ? (nowTick + backoff) : UINT64_MAX;
        ++slot.restartCount;
        slot.state = ManagedServiceState::Restarting;
    }

    /// @brief Escalate sibling restarts according to parent supervisor strategy (`OneForAll` or `RestForOne`).
    /// @param faultIdx Faulted child index. @param nowTick Current tick. @param timerHz Tick rate.
    void applyTreeEscalation(size_t faultIdx, uint64_t nowTick, uint64_t timerHz) noexcept
    {
        const ServiceGenerationSnapshot& snap = activeSnapshot();
        const uint8_t parent                  = snap.entries[faultIdx].parentIdx;
        const SupervisionStrategy strategy
            = (parent == kRootSupervisorIdx) ? snap.entries[faultIdx].strategy : snap.entries[parent].strategy;
        if (strategy == SupervisionStrategy::OneForOne) {
            return;
        }
        const uint8_t faultRank = snap.entries[faultIdx].startRank;
        for (size_t i = 0U; (i < kMaxServices) && (i < snap.serviceCount); ++i) {
            if ((i == faultIdx) || (snap.entries[i].parentIdx != parent)) {
                continue;
            }
            if ((strategy == SupervisionStrategy::RestForOne) && (snap.entries[i].startRank <= faultRank)) {
                continue;
            }
            escalateSiblingSlot(i, nowTick, timerHz);
        }
    }

    /// @brief Restart or isolate one sibling slot while preserving its `maxRestarts` budget.
    /// @param idx Sibling service index. @param nowTick Current tick. @param timerHz Tick rate.
    void escalateSiblingSlot(size_t idx, uint64_t nowTick, uint64_t timerHz) noexcept
    {
        ServiceRuntimeSlot& slot = m_slots[idx];
        if ((slot.state != ManagedServiceState::Ready) && (slot.state != ManagedServiceState::Starting)
            && (slot.state != ManagedServiceState::StandbyFailover)) {
            return;
        }
        slot.primaryPid                   = 0ULL;
        slot.standbyPid                   = 0ULL;
        slot.standbyReady                 = false;
        const GenerationServiceEntry& ent = activeSnapshot().entries[idx];
        if (slot.restartCount >= ent.maxRestarts) {
            slot.state = ManagedServiceState::Failed;
            pauseDependents(idx);
            return;
        }
        scheduleRestartWithBackoff(ent, slot, nowTick, timerHz);
    }

    /// @brief Move active direct and transitive dependents of a permanently `Failed` service into `Stopped`.
    /// @param failedIdx Permanently failed provider index.
    void pauseDependents(size_t failedIdx) noexcept
    {
        uint32_t stoppedMask                  = (1U << static_cast<unsigned int>(failedIdx));
        const ServiceGenerationSnapshot& snap = activeSnapshot();
        for (size_t pos = 0U; (pos < kMaxServices) && (pos < snap.serviceCount); ++pos) {
            const size_t idx = static_cast<size_t>(snap.startOrder[pos]);
            if ((idx >= kMaxServices) || ((snap.entries[idx].depMask & stoppedMask) == 0U)) {
                continue;
            }
            stoppedMask |= (1U << static_cast<unsigned int>(idx));
            if ((m_slots[idx].state == ManagedServiceState::Ready)
                || (m_slots[idx].state == ManagedServiceState::Starting)
                || (m_slots[idx].state == ManagedServiceState::StandbyFailover)) {
                m_slots[idx].primaryPid   = 0ULL;
                m_slots[idx].standbyPid   = 0ULL;
                m_slots[idx].standbyReady = false;
                m_slots[idx].state        = ManagedServiceState::Stopped;
            }
        }
    }

    /// @brief Bounded history of committed immutable service generations.
    ServiceGenerationSnapshot m_generations[kMaxGenerations] {};
    /// @brief Runtime supervision state for the active generation.
    ServiceRuntimeSlot m_slots[kMaxServices] {};
    /// @brief Number of populated slots in `m_generations`.
    size_t m_genCount { 0U };
    /// @brief Slot index of the currently active generation.
    size_t m_activeGenSlot { 0U };
    /// @brief True when critical failure exhausted all rollback targets.
    bool m_emergencyShell { false };
    /// @brief Cumulative count of rollbacks executed.
    uint32_t m_rollbackCount { 0U };
};

} // namespace victorios::sys
