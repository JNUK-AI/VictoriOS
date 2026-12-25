#include "victorios/elf/ExecOps.hpp"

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

using namespace victorios::elf;

/// @brief Verify PCID range, SMP affinity bounds, load cursor clamping, and ProcSpawn validation.
static void verifyBoundsAndAffinity()
{
    const uint32_t slot = __VERIFIER_nondet_uint();
    const uint16_t pcid = computeForkChildPcid(slot);
    VICTORIOS_VERIFY_ASSERT(pcid >= kForkPcidBase);
    VICTORIOS_VERIFY_ASSERT(pcid < static_cast<uint16_t>(kForkPcidBase + kForkPcidModulus));
    VICTORIOS_VERIFY_ASSERT(pcid < 4096U);

    const bool apSched = __VERIFIER_nondet_bool();
    const uint32_t online = __VERIFIER_nondet_uint();
    const uint32_t curCpu = __VERIFIER_nondet_uint();
    const uint32_t ticket = __VERIFIER_nondet_uint();
    const size_t qCount = static_cast<size_t>(__VERIFIER_nondet_uint());
    if (online >= 1U && online <= 64U) {
        const uint32_t cpu = selectUserThreadAffinityCpu(apSched, online, qCount, curCpu, ticket);
        VICTORIOS_VERIFY_ASSERT(cpu < online);
        if (!apSched || online == 1U) {
            VICTORIOS_VERIFY_ASSERT(cpu == 0U);
        }
    }

    const uint64_t bias = __VERIFIER_nondet_ulong();
    const uint64_t span = __VERIFIER_nondet_ulong();
    const uint64_t gapByte = __VERIFIER_nondet_ulong();
    const uint64_t cursor = computeExecLoadCursor(bias, span, gapByte);
    VICTORIOS_VERIFY_ASSERT(cursor <= victorios::mm::kUserMmapLimit);
    if (bias < victorios::mm::kUserMmapLimit) {
        VICTORIOS_VERIFY_ASSERT(cursor >= bias);
    }

    const bool isUser = __VERIFIER_nondet_bool();
    const uint64_t entry = __VERIFIER_nondet_ulong();
    const uint64_t stack = __VERIFIER_nondet_ulong();
    const uint64_t fsBase = __VERIFIER_nondet_ulong();
    if (validateProcSpawnArgs(isUser, entry, stack, fsBase)) {
        VICTORIOS_VERIFY_ASSERT(isUser);
        VICTORIOS_VERIFY_ASSERT(entry != 0ULL && entry < victorios::mm::kUserCanonicalLimit);
        VICTORIOS_VERIFY_ASSERT(stack != 0ULL && stack < victorios::mm::kUserCanonicalLimit);
        VICTORIOS_VERIFY_ASSERT(fsBase < victorios::mm::kUserCanonicalLimit);
    }
}

/// @brief Verify secure-exec digest zeroization, auxv construction, frame scrubbing, and strict path bounds.
static void verifySecureExecFrameAndPath()
{
    victorios::sched::ThreadControlBlock thr {};
    uint8_t secretDigest[victorios::sys::kSha256DigestBytes] {};
    secretDigest[0] = 0xABU;
    secretDigest[31] = 0xCDU;
    armSecureExecState(thr, true, secretDigest);
    VICTORIOS_VERIFY_ASSERT(thr.pendingSecureExec);
    VICTORIOS_VERIFY_ASSERT(!thr.execVerified);

    victorios::sys::Sha256Digest actual {};
    actual.bytes[0] = 0xABU;
    actual.bytes[31] = 0xCDU;
    VICTORIOS_VERIFY_ASSERT(consumeSecureExecState(thr, true, actual));
    VICTORIOS_VERIFY_ASSERT(!thr.pendingSecureExec);
    VICTORIOS_VERIFY_ASSERT(thr.execVerified);
    VICTORIOS_VERIFY_ASSERT(thr.expectedExecDigest[0] == 0U);
    VICTORIOS_VERIFY_ASSERT(thr.expectedExecDigest[31] == 0U);

    victorios::mm::ElfLoadInfo info {};
    info.phdrVaddr = 0x400040ULL;
    info.phentSize = 56U;
    info.phnum = 4U;
    info.entryAddress = 0x401000ULL;
    AuxEntry auxv[kMaxExecAuxEntries] {};
    VICTORIOS_VERIFY_ASSERT(buildExecAuxVector(info, 0ULL, true, auxv) == 6U);
    VICTORIOS_VERIFY_ASSERT(auxv[5].type == kAtSecure && auxv[5].value == 1ULL);
    VICTORIOS_VERIFY_ASSERT(buildExecAuxVector(info, 0x10000000ULL, false, auxv) == 7U);
    VICTORIOS_VERIFY_ASSERT(auxv[6].type == kAtBase && auxv[6].value == 0x10000000ULL);

    victorios::abi::SyscallFrame frame {};
    frame.rbx = __VERIFIER_nondet_ulong();
    frame.rbp = __VERIFIER_nondet_ulong();
    frame.r12 = __VERIFIER_nondet_ulong();
    frame.r15 = __VERIFIER_nondet_ulong();
    frame.arg2 = __VERIFIER_nondet_ulong();
    const uint64_t ep = __VERIFIER_nondet_ulong();
    const uint64_t rsp = __VERIFIER_nondet_ulong();
    resetExecReturnFrame(frame, ep, rsp);
    VICTORIOS_VERIFY_ASSERT(frame.userRip == ep);
    VICTORIOS_VERIFY_ASSERT(frame.userRsp == rsp);
    VICTORIOS_VERIFY_ASSERT(frame.userRflags == victorios::abi::kUserRflagsForced);
    VICTORIOS_VERIFY_ASSERT(frame.rbx == 0ULL && frame.rbp == 0ULL && frame.r12 == 0ULL && frame.r15 == 0ULL);
    VICTORIOS_VERIFY_ASSERT(frame.arg2 == 0ULL);

    char smallBuf[8] {};
    size_t len = 5U;
    VICTORIOS_VERIFY_ASSERT(!appendBoundedPathStrict(smallBuf, len, sizeof(smallBuf), "abcd"));
    VICTORIOS_VERIFY_ASSERT(len == 5U);
}

/// @brief Bounded model checking entry point for `include/victorios/elf/ExecOps.hpp`.
/// @return Zero when every symbolic exec, fork, and spawn invariant holds.
int main()
{
    verifyBoundsAndAffinity();
    verifySecureExecFrameAndPath();
#ifdef VICTORIOS_BMC_VACUITY_PROBE
#if defined(CPROVER)
    __CPROVER_assert(0, "VANGUARD_VACUITY_PROBE");
#else
    __ESBMC_assert(0, "VANGUARD_VACUITY_PROBE");
#endif
#endif
    return 0;
}
