// @esbmc-extra-flags: --unsigned-overflow-check
#include "victorios/sys/VotedPosixProxy.hpp"

#include <stddef.h>
#include <stdint.h>

extern "C" uint32_t __VERIFIER_nondet_uint(void);

#if defined(__ESBMC__)
extern "C" void __VERIFIER_assert(int condition);
#define VICTORIOS_VERIFY_ASSERT(condition) __VERIFIER_assert(condition)
#elif defined(CPROVER)
#define VICTORIOS_VERIFY_ASSERT(condition) __CPROVER_assert((condition), #condition)
#else
#include <assert.h>
#define VICTORIOS_VERIFY_ASSERT(condition) assert(condition)
#endif

/// @brief Symbolically verify `VotedPosixProxy`, outbound replay, and syscall replay bounds.
/// @return Zero on success.
int main()
{
    victorios::sys::VotedPosixProxy proxy {};
    const uint8_t voters   = static_cast<uint8_t>(__VERIFIER_nondet_uint() & 3U);
    const uint8_t quorum   = static_cast<uint8_t>(__VERIFIER_nondet_uint() & 3U);
    const uint8_t standbys = static_cast<uint8_t>(__VERIFIER_nondet_uint() & 3U);
    if (proxy.configure(5U, voters, quorum, standbys, true)) {
        VICTORIOS_VERIFY_ASSERT(proxy.leaderSlot() == 0U);
        VICTORIOS_VERIFY_ASSERT(proxy.standbySlot() == 1U);
        VICTORIOS_VERIFY_ASSERT(proxy.activeReplicaCount() == 2U);

        const uint8_t victim = static_cast<uint8_t>(__VERIFIER_nondet_uint() & 1U);
        bool promoted        = false;
        VICTORIOS_VERIFY_ASSERT(proxy.quarantineSlot(victim, promoted));
        if (victim == 0U) {
            VICTORIOS_VERIFY_ASSERT(promoted && (proxy.leaderSlot() == 1U));
        } else {
            VICTORIOS_VERIFY_ASSERT(!promoted && (proxy.leaderSlot() == 0U));
        }
        VICTORIOS_VERIFY_ASSERT(proxy.activeReplicaCount() == 1U);
        VICTORIOS_VERIFY_ASSERT(proxy.leaderSlot() != victorios::sys::kInvalidPosixReplicaSlot);
    }

    victorios::sys::PosixOutboundReplayLog<4U, 2U> outLog {};
    victorios::abi::IpcMessage req {};
    req.label   = __VERIFIER_nondet_uint();
    req.regs[0] = __VERIFIER_nondet_uint();
    victorios::abi::IpcMessage rep {};
    rep.label   = req.label;
    rep.regs[0] = __VERIFIER_nondet_uint();
    victorios::sys::PosixOutboundRecordSpec spec {};
    spec.target       = victorios::sys::PosixOutboundTarget::Vfs;
    spec.req          = req;
    spec.reqDataCrc   = 0x11U;
    spec.replyRc      = 0LL;
    spec.reply        = rep;
    spec.saveReplyBuf = true;
    int16_t s         = static_cast<int16_t>(-1);
    if (outLog.recordCall(spec, s)) {
        VICTORIOS_VERIFY_ASSERT(s == 0);
        victorios::sys::PosixOutboundReplayResult out {};
        VICTORIOS_VERIFY_ASSERT(outLog.matchReplay(victorios::sys::PosixOutboundTarget::Vfs, req, 0x11U, out));
        VICTORIOS_VERIFY_ASSERT((out.reply.regs[0] == rep.regs[0]) && (out.dataSlot == 0));
        VICTORIOS_VERIFY_ASSERT(!outLog.matchReplay(victorios::sys::PosixOutboundTarget::Vfs, req, 0x11U, out));
    }

    victorios::sys::PosixSyscallReplayLog<4U, 2U> sysLog {};
    const victorios::sys::PosixSyscallArgs scArgs { 10ULL, req.label, 0ULL,
        static_cast<uint64_t>(__VERIFIER_nondet_uint()), 0x55ULL };
    if (sysLog.record(scArgs, static_cast<int64_t>(rep.regs[0]), 16U, s)) {
        VICTORIOS_VERIFY_ASSERT(s == 0);
        victorios::sys::PosixSyscallRecord r {};
        victorios::sys::PosixSyscallArgs badArgs = scArgs;
        badArgs.arg2 ^= 1ULL;
        VICTORIOS_VERIFY_ASSERT(!sysLog.matchReplay(badArgs, r));
        VICTORIOS_VERIFY_ASSERT(sysLog.matchReplay(scArgs, r));
        VICTORIOS_VERIFY_ASSERT((r.retVal == static_cast<int64_t>(rep.regs[0])) && (r.dataLen == 16U));
    }

    VICTORIOS_VERIFY_ASSERT(victorios::sys::VotedPosixProxy::isPooledClientBadge(0x100ULL));
    VICTORIOS_VERIFY_ASSERT(!victorios::sys::VotedPosixProxy::isPooledClientBadge(0x05ULL));
    victorios::abi::IpcMessage pReq {};
    pReq.label   = static_cast<uint64_t>(victorios::ipc::PosixOp::GetCreds);
    pReq.regs[1] = 1ULL;
    VICTORIOS_VERIFY_ASSERT(victorios::sys::VotedPosixProxy::classifyPosixReqSlice(pReq, true).empty());
    VICTORIOS_VERIFY_ASSERT(victorios::sys::VotedPosixProxy::classifyPosixReplySlice(pReq, rep, true).empty());
    const victorios::sys::IpcBufSlice outVfsSlice
        = victorios::sys::VotedPosixProxy::classifyOutboundReqSlice(victorios::sys::PosixOutboundTarget::Vfs, req);
    VICTORIOS_VERIFY_ASSERT(outVfsSlice.copyCredsTail);
    VICTORIOS_VERIFY_ASSERT(victorios::sys::VotedPosixProxy::classifyOutboundReplySlice(
        victorios::sys::PosixOutboundTarget::Init, 0ULL, 0LL)
            .empty());

#ifdef VICTORIOS_BMC_VACUITY_PROBE
#if defined(CPROVER)
    __CPROVER_assert(0, "VANGUARD_VACUITY_PROBE");
#else
    __ESBMC_assert(0, "VANGUARD_VACUITY_PROBE");
#endif
#endif

    return 0;
}
