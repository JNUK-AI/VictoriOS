#include "KernelDeclarations.hpp"
#include "victorios/sys/ForwardSecureAudit.hpp"
#include "victorios/sys/SimplexWorkerSupervisor.hpp"
#include "victorios/sys/VotedSecurityGate.hpp"

#include <stddef.h>
#include <stdint.h>

/// @brief Ring-0 forward-secure `/proc/security` audit telemetry and containment wrapper.
namespace victorios::kernel {

namespace {

/// @brief Singleton Ring-0 ratcheting audit chain state.
/// @return Mutable reference to the kernel audit epoch state.
/// @satisfies VICTORIOS-INTRUSION-002-02
victorios::sys::AuditEpochState& kernelAuditState() noexcept
{
    static victorios::sys::AuditEpochState state {};
    return state;
}

/// @brief Cached latest single-line `/proc/security` denial string.
/// @return Mutable pointer to the 64-byte line buffer.
/// @satisfies VICTORIOS-INTRUSION-002-02
char* lastAuditLine() noexcept
{
    static char line[64] {};
    return line;
}

/// @brief Singleton Ring-0 security policy vote ballot.
/// @return Mutable reference to the kernel `VoteBallot`.
/// @satisfies VICTORIOS-INTRUSION-002-02
victorios::sys::VoteBallot& kernelPolicyBallot() noexcept
{
    static victorios::sys::VoteBallot ballot {};
    return ballot;
}

/// @brief Singleton Ring-0 pre-auth Simplex worker supervision slot.
/// @return Mutable reference to the supervised `SimplexSlot`.
/// @satisfies VICTORIOS-INTRUSION-002-02
victorios::sys::SimplexSlot& kernelSimplexSlot() noexcept
{
    static victorios::sys::SimplexSlot slot {};
    return slot;
}

} // namespace

/// @brief Seed the forward-secure audit epoch key from kernel entropy during boot.
/// @satisfies VICTORIOS-INTRUSION-002-02
void initKernelSecurityAudit() noexcept
{
    uint8_t seed[32] {};
    // misra-cpp23-exempt: MISRA-M23-039 (best-effort-cleanup) - checked via non-zero seedAuditEpochKey guard
    (void)kernelRandomBytes(seed, sizeof(seed));
    {
        victorios::smp::ScopedLockGuard guard(kernelState().auditLock);
        // misra-cpp23-exempt: MISRA-M23-039 (best-effort-cleanup) - unseeded state fails closed in appendAuditRecord
        (void)victorios::sys::seedAuditEpochKey(kernelAuditState(), seed);
    }
    victorios::mm::zeroizeBytes(seed, sizeof(seed));
}

/// @brief Seal one kernel security event into the forward-secure `BLAKE3` audit chain.
/// @return True when sealed and formatted cleanly.
/// @satisfies VICTORIOS-INTRUSION-002-02
bool recordKernelSecurityEvent(victorios::sys::AuditEventKind kind, uint32_t subjectId) noexcept
{
    uint8_t mac[32] {};
    victorios::smp::ScopedLockGuard guard(kernelState().auditLock);
    if (!victorios::sys::appendAuditRecord(kernelAuditState(), kind, subjectId, mac)) {
        return false;
    }
    return victorios::sys::formatBosunDenialLine(kind, subjectId, lastAuditLine(), 64U) > 0U;
}

/// @brief Copy the latest `/proc/security` single-line event record into caller buffer.
/// @param outBuf Destination text buffer.
/// @param outCap Capacity of `outBuf` in bytes.
/// @return Bytes copied excluding null terminator.
/// @satisfies VICTORIOS-INTRUSION-002-02
size_t readProcSecurity(char* outBuf, size_t outCap) noexcept
{
    if ((outBuf == nullptr) || (outCap == 0U)) {
        return 0U;
    }
    victorios::smp::ScopedLockGuard guard(kernelState().auditLock);
    const char* src = lastAuditLine();
    size_t n        = 0U;
    while ((src[n] != '\0') && (n + 1U < outCap)) {
        outBuf[n] = src[n];
        ++n;
    }
    outBuf[n] = '\0';
    return n;
}

/// @brief Copy the latest sealed 32-byte chain MAC for authenticated remote audit draining.
/// @param outMac Destination 32-byte digest buffer.
/// @param epochOut Output current audit epoch counter.
/// @return True when copied cleanly.
/// @satisfies VICTORIOS-INTRUSION-002-02
bool drainSealedAuditBatch(uint8_t outMac[32], uint64_t& epochOut) noexcept
{
    if (outMac == nullptr) {
        return false;
    }
    victorios::smp::ScopedLockGuard guard(kernelState().auditLock);
    const victorios::sys::AuditEpochState& state = kernelAuditState();
    for (size_t i = 0U; i < 32U; ++i) {
        outMac[i] = state.chainMac[i];
    }
    epochOut = state.epoch;
    return true;
}

/// @brief Halt, zeroise, quarantine suspect frame, and audit one Simplex pre-auth worker fault.
/// @param reason Fault reason triggering containment.
/// @param frameAddr Suspect physical frame address to quarantine (or `0` when none).
/// @return True when trapped, wiped, and quarantined cleanly.
/// @satisfies VICTORIOS-INTRUSION-002-02
bool containKernelSimplexWorker(victorios::sys::WorkerFaultReason reason, uint64_t frameAddr) noexcept
{
    KernelState& st = kernelState();
    if (st.activePageBackend == nullptr) {
        return false;
    }
    victorios::sys::SimplexSlot& slot = kernelSimplexSlot();
    if (!victorios::sys::handleWorkerTrap(slot, reason, frameAddr)) {
        return false;
    }
    bool quarantined = false;
    {
        victorios::smp::ScopedLockGuard pmmGuard(st.pmmLock);
        quarantined = victorios::sys::zeroiseAndQuarantine(slot, *st.activePageBackend->allocator);
    }
    // misra-cpp23-exempt: MISRA-M23-039 (best-effort-cleanup) - best-effort audit after worker containment
    (void)recordKernelSecurityEvent(victorios::sys::AuditEventKind::SimplexContain, static_cast<uint32_t>(reason));
    return quarantined;
}

/// @brief Record one replica vote on the active kernel policy mutation ballot and audit commits.
/// @param voterId Zero-based replica voter identifier.
/// @param digest Candidate policy digest endorsed by `voterId`.
/// @param outCommitted Output flag set true once strict majority commits the ballot.
/// @return True when the vote matched the active proposal digest.
/// @satisfies VICTORIOS-INTRUSION-002-02
bool submitKernelPolicyVote(uint8_t voterId, uint64_t digest, bool& outCommitted) noexcept
{
    outCommitted  = false;
    bool accepted = false;
    {
        victorios::smp::ScopedLockGuard guard(kernelState().auditLock);
        victorios::sys::VoteBallot& ballot = kernelPolicyBallot();
        accepted                           = victorios::sys::submitPolicyVote(ballot, voterId, digest);
        if (accepted && victorios::sys::commitQuorumMutation(ballot)) {
            outCommitted = true;
        }
    }
    if (outCommitted) {
        // misra-cpp23-exempt: MISRA-M23-039 (best-effort-cleanup) - best-effort audit after quorum commit
        (void)recordKernelSecurityEvent(
            victorios::sys::AuditEventKind::QuorumCommit, static_cast<uint32_t>(digest & 0xFFFFFFFFULL));
    }
    return accepted;
}

} // namespace victorios::kernel
