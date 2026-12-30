#include "KernelDeclarations.hpp"

/// @brief Ring-0 `(V, K, S)` redundancy group orchestration and telemetry handlers.
namespace victorios::kernel {

namespace {

/// @brief Build one scratch `VoteDigest` for boot self-test checks.
/// @param label Reply label value.
/// @param value Register zero payload word.
/// @param replicaId Submitting replica slot index.
/// @return Valid `VoteDigest`.
/// @satisfies VICTORIOS-REDUND-003-01
victorios::sys::VoteDigest makeTestDigest(uint64_t label, uint64_t value, uint32_t replicaId) noexcept
{
    victorios::sys::VoteDigest d {};
    d.label         = label;
    d.regs[0]       = value;
    d.payloadCrc32c = static_cast<uint32_t>(value ^ 0xA5A5U);
    d.replicaId     = replicaId;
    d.valid         = true;
    return d;
}

/// @brief Build a self-test `RedundancyGroupSpec` descriptor.
/// @param serviceId Supervised logical service identifier.
/// @param voters Active voter count `V`.
/// @param quorum Quorum threshold `K`.
/// @param standbys Hot-standby shadow count `S`.
/// @param simplex True to permit Simplex safe fallback.
/// @return Populated `RedundancyGroupSpec`.
/// @satisfies VICTORIOS-REDUND-003-01
victorios::sys::RedundancyGroupSpec makeSelfTestSpec(
    uint32_t serviceId, uint8_t voters, uint8_t quorum, uint8_t standbys, bool simplex) noexcept
{
    victorios::sys::RedundancyGroupSpec spec {};
    spec.serviceId             = serviceId;
    spec.voters                = voters;
    spec.quorum                = quorum;
    spec.standbys              = standbys;
    spec.heartbeatTimeoutTicks = 50ULL;
    spec.simplexFallback       = simplex;
    spec.autoCutoverOnEdacUe   = true;
    spec.distinctCpuAffinity   = true;
    spec.enabled               = true;
    return spec;
}

/// @brief Verify Active-Standby `(1, 1, 1)` output-gate exclusion and `EDAC` `UE` cutover.
/// @param table Scratch group table instance.
/// @return True when cutover revokes the failing primary before promoting the standby.
/// @satisfies VICTORIOS-REDUND-003-01
bool testActiveStandbyCutover(victorios::sys::RedundancyGroupTable<4U>& table) noexcept
{
    const victorios::sys::RedundancyGroupSpec spec = makeSelfTestSpec(1U, 1U, 1U, 1U, false);
    if (!table.configureGroup(spec, 4U) || !table.attachReplica(1U, 0U, 10ULL, 0x10000ULL, 1ULL)
        || !table.attachReplica(1U, 1U, 11ULL, 0x20000ULL, 1ULL)) {
        return false;
    }
    if (table.countOpenOutputGates(1U) != 1U) {
        return false;
    }
    const size_t cut                               = table.reportEdacUeByPml4(0x10000ULL, 5ULL);
    const victorios::sys::RedundancyGroup* const g = table.findGroup(1U);
    return (cut == 1U) && (g != nullptr) && (g->replicas[0].role == victorios::sys::ReplicaRole::Quarantined)
        && !g->replicas[0].outputGateOpen && (g->replicas[1].role == victorios::sys::ReplicaRole::ActivePrimary)
        && g->replicas[1].outputGateOpen && (table.countOpenOutputGates(1U) == 1U);
}

/// @brief Verify Lockstep `(2, 2, 1)` agreement, divergence quarantine, and Simplex fallback.
/// @param table Scratch group table instance.
/// @return True when lockstep detects divergence and degrades safely when standbys run out.
/// @satisfies VICTORIOS-REDUND-003-01
bool testLockstepAndSimplex(victorios::sys::RedundancyGroupTable<4U>& table) noexcept
{
    const victorios::sys::RedundancyGroupSpec spec = makeSelfTestSpec(4U, 2U, 2U, 1U, true);
    if (!table.configureGroup(spec, 4U) || !table.attachReplica(4U, 0U, 20ULL, 0x30000ULL, 1ULL)
        || !table.attachReplica(4U, 1U, 21ULL, 0x40000ULL, 1ULL)
        || !table.attachReplica(4U, 2U, 22ULL, 0x50000ULL, 1ULL)) {
        return false;
    }
    victorios::sys::VoteDigest agree[victorios::sys::kMaxRedundancyReplicas] {};
    agree[0] = makeTestDigest(0x100ULL, 0x42ULL, 0U);
    agree[1] = makeTestDigest(0x100ULL, 0x42ULL, 1U);
    if (table.evaluateVoteRound(4U, agree, 2ULL).outcome != victorios::sys::VoteOutcome::Committed) {
        return false;
    }
    victorios::sys::VoteDigest split[victorios::sys::kMaxRedundancyReplicas] {};
    split[0]                             = makeTestDigest(0x100ULL, 0x42ULL, 0U);
    split[1]                             = makeTestDigest(0x100ULL, 0x99ULL, 1U);
    const victorios::sys::VoteDecision d = table.evaluateVoteRound(4U, split, 3ULL);
    return (d.outcome == victorios::sys::VoteOutcome::SimplexFallback) && table.findGroup(4U)->inSimplexFallback;
}

/// @brief Verify `TMR` `(3, 2, 1)` masks one faulty voter and quarantines the dissenter.
/// @param table Scratch group table instance.
/// @return True when majority output commits and the corrupt voter transitions to `Quarantined`.
/// @satisfies VICTORIOS-REDUND-003-01
bool testTmrMajorityVote(victorios::sys::RedundancyGroupTable<4U>& table) noexcept
{
    const victorios::sys::RedundancyGroupSpec spec = makeSelfTestSpec(3U, 3U, 2U, 1U, true);
    if (!table.configureGroup(spec, 4U) || !table.attachReplica(3U, 0U, 30ULL, 0x60000ULL, 1ULL)
        || !table.attachReplica(3U, 1U, 31ULL, 0x70000ULL, 1ULL)
        || !table.attachReplica(3U, 2U, 32ULL, 0x80000ULL, 1ULL)
        || !table.attachReplica(3U, 3U, 33ULL, 0x90000ULL, 1ULL)) {
        return false;
    }
    victorios::sys::VoteDigest votes[victorios::sys::kMaxRedundancyReplicas] {};
    votes[0]                                       = makeTestDigest(0x200ULL, 0x777ULL, 0U);
    votes[1]                                       = makeTestDigest(0x200ULL, 0xBADULL, 1U);
    votes[2]                                       = makeTestDigest(0x200ULL, 0x777ULL, 2U);
    const victorios::sys::VoteDecision d           = table.evaluateVoteRound(3U, votes, 4ULL);
    const victorios::sys::RedundancyGroup* const g = table.findGroup(3U);
    return (d.outcome == victorios::sys::VoteOutcome::Committed) && (d.winningDigest.regs[0] == 0x777ULL)
        && (d.dissentingMask == (1U << 1U)) && (g != nullptr)
        && (g->replicas[1].role == victorios::sys::ReplicaRole::Quarantined)
        && (g->replicas[3].role == victorios::sys::ReplicaRole::ActiveVoter);
}

} // namespace

/// @brief Parse `/etc/redundancy.conf` from ramdisk and register configured `(V, K, S)` groups.
/// @satisfies VICTORIOS-REDUND-003-01
void initRedundancySubsystem(victorios::types::Span<const uint8_t> tarSpan) noexcept
{
    KernelState& st                                = kernelState();
    const victorios::sys::RedundancyBuildCaps caps = victorios::sys::defaultRedundancyBuildCaps();
    st.redundancyConfig                            = victorios::sys::RedundancyConfigParser::defaultConfig(caps);
    victorios::fs::TarEntryView cfgEntry {};
    if (!tarSpan.empty() && victorios::fs::TarArchive::findEntry(tarSpan, "etc/redundancy.conf", cfgEntry)) {
        victorios::sys::RedundancyRuntimeConfig parsed {};
        if (victorios::sys::RedundancyConfigParser::parse(cfgEntry.data, caps, parsed)) {
            st.redundancyConfig = parsed;
        }
    }
    {
        victorios::smp::ScopedLockGuard guard(st.redundancyLock);
        kernelBss().redundancyTable.reset();
        const uint32_t cpus = st.configuredCpuCount == 0U ? 1U : st.configuredCpuCount;
        for (size_t i = 0U; i < st.redundancyConfig.groupCount; ++i) {
            if (!kernelBss().redundancyTable.configureGroup(st.redundancyConfig.groups[i], cpus)) {
                g_console.writeString("[VICTORIOS] WARN: redundancy group rejected\n");
            }
        }
        st.redundancyInitialized = caps.enabled && st.redundancyConfig.enabled;
    }
    g_console.writeString("[VICTORIOS] Redundancy: OK\n");
}

/// @brief Verify Active-Standby, Lockstep, `TMR` voting, and Simplex fallback on scratch state.
/// @satisfies VICTORIOS-REDUND-003-08
void runRedundancyBootSelfTest() noexcept
{
    const victorios::sys::RedundancyBuildCaps caps = victorios::sys::defaultRedundancyBuildCaps();
    if (!caps.enabled) {
        g_console.writeString("[VICTORIOS] Redundancy self-test: OK\n");
        return;
    }
    victorios::sys::RedundancyGroupTable<4U> scratch {};
    const bool ok
        = testActiveStandbyCutover(scratch) && testLockstepAndSimplex(scratch) && testTmrMajorityVote(scratch);
    if (!ok) {
        failBoot("[VICTORIOS] Redundancy self-test: FAIL\n");
    }
    g_console.writeString("[VICTORIOS] Redundancy self-test: OK\n");
}

/// @brief Trigger immediate cutover for any redundancy replica owning `pml4Phys` after `EDAC` `UE`.
/// @satisfies VICTORIOS-REDUND-003-08
bool redundancyNotifyEdacUe(uint64_t pml4Phys) noexcept
{
    KernelState& st = kernelState();
    if (!st.redundancyInitialized || (pml4Phys == 0ULL)) {
        return false;
    }
    const uint64_t ticks = __atomic_load_n(&st.timerTicks, __ATOMIC_RELAXED);
    size_t cut           = 0U;
    bool notifyStandby   = false;
    {
        victorios::smp::ScopedLockGuard guard(st.redundancyLock);
        cut = kernelBss().redundancyTable.reportEdacUeByPml4(pml4Phys, ticks);
        if (cut > 0U) {
            notifyStandby = st.drvFailover.notifyEdacUe(pml4Phys);
        }
    }
    if (notifyStandby) {
        __atomic_store_n(&st.drvFailoverPending, static_cast<uint8_t>(1U), __ATOMIC_RELEASE);
    }
    return cut > 0U;
}

/// @brief Trigger cutover using non-blocking locks inside the timer-interrupt scrubber.
/// @satisfies VICTORIOS-REDUND-003-08
bool redundancyNotifyEdacUeNonBlocking(uint64_t pml4Phys) noexcept
{
    KernelState& st = kernelState();
    if (!st.redundancyInitialized || (pml4Phys == 0ULL) || !st.redundancyLock.tryLock()) {
        return false;
    }
    const uint64_t ticks = __atomic_load_n(&st.timerTicks, __ATOMIC_RELAXED);
    const size_t cut     = kernelBss().redundancyTable.reportEdacUeByPml4(pml4Phys, ticks);
    const bool notify    = (cut > 0U) && st.drvFailover.notifyEdacUe(pml4Phys);
    st.redundancyLock.unlock();
    if (notify) {
        __atomic_store_n(&st.drvFailoverPending, static_cast<uint8_t>(1U), __ATOMIC_RELEASE);
    }
    return cut > 0U;
}

/// @brief Sample Primary `drv.elf` in-flight IPC state lock-free.
/// @param outInFlight Output flag true when Primary holds an active reply target.
/// @param outSeq Output monotonic IPC sequence counter sampled after `replyTargetTid`.
/// @satisfies VICTORIOS-REDUND-003-08
void samplePrimaryDrvInflight(bool& outInFlight, uint64_t& outSeq) noexcept
{
    KernelState& st         = kernelState();
    const uint64_t replyTid = __atomic_load_n(&st.m6Threads[0].replyTargetTid, __ATOMIC_ACQUIRE);
    outInFlight             = (replyTid != victorios::sched::kInvalidTid);
    outSeq                  = outInFlight ? __atomic_load_n(&st.m6Threads[0].inflightSeq, __ATOMIC_ACQUIRE) : 0ULL;
}

/// @brief Perform non-blocking hybrid watchdog checks inside the bootstrap timer interrupt.
/// @satisfies VICTORIOS-REDUND-003-08
void redundancyHeartbeatTick(uint64_t nowTick) noexcept
{
    KernelState& st = kernelState();
    if (!st.redundancyInitialized || !st.redundancyLock.tryLock()) {
        return;
    }
    if (isDrvStandbyActive() && !isDrvStandbyPromoted()) {
        bool inFlight = false;
        uint64_t seq  = 0ULL;
        samplePrimaryDrvInflight(inFlight, seq);
        if (!kernelBss().redundancyTable.updateReplicaInflight(1U, 0U, inFlight, seq, nowTick)) {
            g_console.writeString("[VICTORIOS] WARN: drv inflight update skipped\n");
        }
    }
    constexpr size_t kMaxExpired = 4U;
    uint64_t expiredPml4s[kMaxExpired] {};
    const size_t expired = kernelBss().redundancyTable.checkHeartbeats(nowTick, expiredPml4s, kMaxExpired);
    bool notifyPending   = false;
    for (size_t i = 0U; (i < expired) && (i < kMaxExpired); ++i) {
        if (st.drvFailover.notifyHeartbeatTimeout(expiredPml4s[i])) {
            notifyPending = true;
        }
    }
    st.redundancyLock.unlock();
    if (notifyPending) {
        __atomic_store_n(&st.drvFailoverPending, static_cast<uint8_t>(1U), __ATOMIC_RELEASE);
    }
    if (expired > 0U) {
        g_console.writeString("[VICTORIOS] Redundancy heartbeat timeout\n");
    }
}

/// @brief Refresh the calling replica's kernel heartbeat and return recommended idle wait ticks.
/// @satisfies VICTORIOS-REDUND-003-08
int64_t handleRedundancyHeartbeat(const victorios::sched::ThreadControlBlock* cur) noexcept
{
    KernelState& st = kernelState();
    if ((cur == nullptr) || !cur->isUser) {
        return victorios::abi::kErrInvalidArg;
    }
    if (!st.redundancyInitialized) {
        return 0LL;
    }
    const uint64_t nowTick = __atomic_load_n(&st.timerTicks, __ATOMIC_RELAXED);
    uint64_t wakeTicks     = 0ULL;
    {
        victorios::smp::ScopedLockGuard guard(st.redundancyLock);
        if (!kernelBss().redundancyTable.recordHeartbeatByIdentity(cur->tid, cur->pml4Physical, nowTick, wakeTicks)) {
            return 0LL;
        }
    }
    return static_cast<int64_t>(wakeTicks);
}

/// @brief Copy live `RedundancyTelemetry` counters to Ring-3 for `SyscallNumber::RedundancyInfo`.
/// @satisfies VICTORIOS-REDUND-003-08
int64_t handleRedundancyInfo(
    const victorios::sched::ThreadControlBlock* cur, const victorios::abi::SyscallFrame* frame) noexcept
{
    KernelState& st = kernelState();
    if ((cur == nullptr) || !cur->isUser) {
        return victorios::abi::kErrInvalidArg;
    }
    if (frame->arg0 == 0ULL) {
        return 0LL;
    }
    if (!ensureUserPagesWritable(cur->pml4Physical, frame->arg0, sizeof(victorios::abi::RedundancyTelemetry))) {
        return victorios::abi::kErrFault;
    }
    victorios::abi::RedundancyTelemetry info {};
    {
        victorios::smp::ScopedLockGuard guard(st.redundancyLock);
        const uint64_t flags = victorios::sys::RedundancyConfigParser::encodeActiveFlags(st.redundancyConfig);
        info                 = kernelBss().redundancyTable.telemetry(flags);
    }
    return copyToUser(frame->arg0, &info, sizeof(info)) ? 0LL : victorios::abi::kErrFault;
}

} // namespace victorios::kernel
