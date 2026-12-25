#include "victorios/sys/SignalSyscallOps.hpp"

#include <stddef.h>
#include <stdint.h>

extern "C" {
/// @brief Symbolic 64-bit unsigned integer supplied by the model checker.
/// @return Nondeterministic 64-bit value.
uint64_t __VERIFIER_nondet_ulong(void);
/// @brief Symbolic 32-bit unsigned integer supplied by the model checker.
/// @return Nondeterministic 32-bit value.
uint32_t __VERIFIER_nondet_uint(void);
/// @brief Symbolic boolean supplied by the model checker.
/// @return Nondeterministic boolean value.
bool __VERIFIER_nondet_bool(void);
}

#if defined(__ESBMC__)
extern "C" void __VERIFIER_assert(int condition);
/// @brief Assert that condition holds on every feasible execution path.
#define VICTORIOS_VERIFY_ASSERT(condition) __VERIFIER_assert(condition)
#elif defined(CPROVER)
/// @brief Assert that condition holds on every feasible execution path.
#define VICTORIOS_VERIFY_ASSERT(condition) __CPROVER_assert((condition), #condition)
#else
#include <assert.h>
/// @brief Assert that condition holds on every feasible execution path.
#define VICTORIOS_VERIFY_ASSERT(condition) assert(condition)
#endif

using namespace victorios::sys;

/// @brief Verify 64-bit signal validation, mask sanitization, and SigReturn frame hardening.
static void verifySignalAndSigReturn()
{
    const uint64_t rawSig = __VERIFIER_nondet_ulong();
    const bool allowZero = __VERIFIER_nondet_bool();
    int32_t outSig = 0;
    const bool valid = validateSignalNumber64(rawSig, allowZero, outSig);
    if (valid) {
        VICTORIOS_VERIFY_ASSERT(outSig >= (allowZero ? 0 : 1));
        VICTORIOS_VERIFY_ASSERT(outSig <= kMaxSignalNumber);
        VICTORIOS_VERIFY_ASSERT(static_cast<uint64_t>(outSig) == rawSig);
    } else {
        VICTORIOS_VERIFY_ASSERT(rawSig > static_cast<uint64_t>(kMaxSignalNumber) || (rawSig == 0ULL && !allowZero));
    }
    VICTORIOS_VERIFY_ASSERT(!validateSignalNumber64((1ULL << 32U) | 9ULL, true, outSig));

    const uint64_t rawMask = __VERIFIER_nondet_ulong();
    const uint64_t cleanMask = sanitizeSignalMask(rawMask);
    VICTORIOS_VERIFY_ASSERT((cleanMask & signalBit(kSigNumKill)) == 0ULL);
    VICTORIOS_VERIFY_ASSERT((cleanMask & signalBit(kSigNumStop)) == 0ULL);

    const uint64_t rawRsp = __VERIFIER_nondet_ulong();
    uint64_t ufAddr = 0ULL;
    if (computeSigReturnFrameAddr(rawRsp, ufAddr)) {
        VICTORIOS_VERIFY_ASSERT(rawRsp >= sizeof(uint64_t));
        VICTORIOS_VERIFY_ASSERT(ufAddr == rawRsp - sizeof(uint64_t));
        VICTORIOS_VERIFY_ASSERT(ufAddr != 0ULL && ufAddr < victorios::mm::kUserCanonicalLimit);
        VICTORIOS_VERIFY_ASSERT(sizeof(UserSignalFrame) <= (victorios::mm::kUserCanonicalLimit - ufAddr));
    }

    UserSignalFrame uf {};
    uf.rip = __VERIFIER_nondet_ulong();
    uf.rsp = __VERIFIER_nondet_ulong();
    uf.rflags = __VERIFIER_nondet_ulong();
    victorios::arch::x86_64::InterruptFrame iret {};
    buildSanitizedSigReturnFrame(uf, iret);
    VICTORIOS_VERIFY_ASSERT(iret.cs == kSigReturnUserCs);
    VICTORIOS_VERIFY_ASSERT(iret.ss == kSigReturnUserSs);
    VICTORIOS_VERIFY_ASSERT((iret.cs & 3ULL) == 3ULL);
    VICTORIOS_VERIFY_ASSERT((iret.rflags & 0x0000000000077100ULL) == 0ULL);
    VICTORIOS_VERIFY_ASSERT((iret.rflags & victorios::abi::kUserRflagsForced) == victorios::abi::kUserRflagsForced);
}

/// @brief Verify alternate stack bounds, SigReturn depth restoration, SigQueue, and SetItimer decoding.
static void verifyAltStackAndItimer()
{
    victorios::sched::ThreadControlBlock thr {};
    UserAltStack ss {};
    ss.sp = __VERIFIER_nondet_ulong();
    ss.size = __VERIFIER_nondet_ulong();
    ss.flags = 0;
    const int64_t altRes = applyUserAltStack(thr, ss);
    if (altRes == 0LL) {
        VICTORIOS_VERIFY_ASSERT(ss.size >= kMinAltStackBytes);
        VICTORIOS_VERIFY_ASSERT(ss.sp != 0ULL && ss.sp < victorios::mm::kUserCanonicalLimit);
        VICTORIOS_VERIFY_ASSERT(ss.size <= (victorios::mm::kUserCanonicalLimit - ss.sp));
    }

    thr.altStackFlags = kAltStackOnStack;
    thr.altStackDepth = 1U;
    thr.inSigSuspend = true;
    restoreSigReturnThreadState(thr, ~0ULL);
    VICTORIOS_VERIFY_ASSERT(!thr.inSigSuspend);
    VICTORIOS_VERIFY_ASSERT(thr.altStackDepth == 0U);
    VICTORIOS_VERIFY_ASSERT((thr.altStackFlags & kAltStackOnStack) == 0U);
    VICTORIOS_VERIFY_ASSERT((thr.sigMask & signalBit(kSigNumKill)) == 0ULL);

    const uint64_t fAddr = __VERIFIER_nondet_ulong();
    const uint64_t aBase = __VERIFIER_nondet_ulong();
    const uint64_t aSize = __VERIFIER_nondet_ulong();
    if (isFrameOnAltStack(fAddr, aBase, aSize, 0U, kSigFlagOnStack)) {
        VICTORIOS_VERIFY_ASSERT(aBase != 0ULL);
        VICTORIOS_VERIFY_ASSERT(fAddr >= aBase);
        VICTORIOS_VERIFY_ASSERT((fAddr - aBase) < aSize);
    }

    const uint64_t itimerArg = __VERIFIER_nondet_ulong();
    const DecodedItimerArgs dec = decodeSetItimerArg0(itimerArg);
    VICTORIOS_VERIFY_ASSERT(dec.which <= 255U);
    VICTORIOS_VERIFY_ASSERT(dec.sig >= 0 && dec.sig <= 255);
    VICTORIOS_VERIFY_ASSERT(dec.valueTicks <= 0x0000FFFFFFFFFFFFULL);
}

/// @brief Bounded model checking entry point for `include/victorios/sys/SignalSyscallOps.hpp`.
/// @return Zero when every symbolic signal syscall invariant holds.
int main()
{
    verifySignalAndSigReturn();
    verifyAltStackAndItimer();
#ifdef VICTORIOS_BMC_VACUITY_PROBE
#if defined(CPROVER)
    __CPROVER_assert(0, "VANGUARD_VACUITY_PROBE");
#else
    __ESBMC_assert(0, "VANGUARD_VACUITY_PROBE");
#endif
#endif
    return 0;
}
