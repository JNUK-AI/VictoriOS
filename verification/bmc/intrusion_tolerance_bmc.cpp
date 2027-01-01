#include "victorios/sys/ForwardSecureAudit.hpp"
#include "victorios/sys/SimplexWorkerSupervisor.hpp"
#include "victorios/sys/VotedSecurityGate.hpp"

#include <assert.h>
#include <stdint.h>

extern "C" unsigned char __VERIFIER_nondet_uchar();
extern "C" unsigned long long __VERIFIER_nondet_ulonglong();

int main()
{
    victorios::sys::SimplexSlot slot {};
    slot.ephemeralKey[0] = 0xAAU;
    assert(victorios::sys::handleWorkerTrap(slot, victorios::sys::WorkerFaultReason::CetTrap, 0x1000ULL));
    assert(!victorios::sys::respawnVerifiedWorker(slot, true, 10ULL));
    assert(victorios::sys::zeroiseAndQuarantine(slot));
    const uint8_t idx = __VERIFIER_nondet_uchar() & 31U;
    assert(slot.ephemeralKey[idx] == 0U);
    assert(victorios::sys::respawnVerifiedWorker(slot, true, 10ULL));

    const uint64_t nowTick = 10ULL + (__VERIFIER_nondet_ulonglong() & 63ULL);
    const bool timedOut    = victorios::sys::checkInflightTimeout(slot, nowTick);
    if (nowTick > 60ULL) {
        assert(timedOut);
    }

    victorios::sys::VoteBallot ballot {};
    victorios::sys::resetVoteRound(ballot, victorios::sys::PolicyMutation::Firewall, 0x55AAULL);
    assert(victorios::sys::submitPolicyVote(ballot, 0U, 0x55AAULL));
    assert(!victorios::sys::submitPolicyVote(ballot, 0U, 0x55AAULL));
    assert(!victorios::sys::commitQuorumMutation(ballot));
    assert(victorios::sys::submitPolicyVote(ballot, 1U, 0x55AAULL));
    assert(victorios::sys::commitQuorumMutation(ballot));

    char line[64] {};
    assert(victorios::sys::formatBosunDenialLine(victorios::sys::AuditEventKind::PledgeDeny, 0x12U, line, 64U) > 0U);

    victorios::sys::AuditEpochState audit {};
    uint8_t seed[32] {};
    seed[0] = 0x5AU;
    assert(victorios::sys::seedAuditEpochKey(audit, seed));
    uint8_t mac[32] {};
    assert(victorios::sys::appendAuditRecord(audit, victorios::sys::AuditEventKind::FirewallDrop, 7U, mac));
    assert(audit.epoch == 1ULL);

#ifdef VICTORIOS_BMC_VACUITY_PROBE
#if defined(CPROVER)
    __CPROVER_assert(0, "VANGUARD_VACUITY_PROBE");
#else
    __ESBMC_assert(0, "VANGUARD_VACUITY_PROBE");
#endif
#endif
    return 0;
}
