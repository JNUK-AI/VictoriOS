// @esbmc-extra-flags: --unsigned-overflow-check
#include "victorios/mm/VmSyscallOps.hpp"
#include "victorios/sys/SignalState.hpp"

#include <stddef.h>
#include <stdint.h>

extern "C" {
/// @brief Symbolic 64-bit unsigned integer supplied by the model checker.
/// @return Nondeterministic 64-bit value.
uint64_t __VERIFIER_nondet_ulong(void);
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

using namespace victorios::mm;

/// @brief Verify resource limit wraparound safety and mmap bump-allocator bounds.
static void verifyLimitsAndBump()
{
    ProcessVmLimits lim {};
    lim.mappedBytes         = __VERIFIER_nondet_ulong();
    lim.rlimitAs            = __VERIFIER_nondet_ulong();
    lim.rlimitMemlock       = __VERIFIER_nondet_ulong();
    lim.mlockFuture         = __VERIFIER_nondet_bool();
    const uint64_t reqBytes = __VERIFIER_nondet_ulong();

    const int64_t limRes = checkVmResourceLimits(lim, reqBytes);
    if (lim.rlimitAs != ~0ULL && (reqBytes > lim.rlimitAs || lim.mappedBytes > lim.rlimitAs - reqBytes)) {
        VICTORIOS_VERIFY_ASSERT(limRes == victorios::abi::kErrNoMem);
    } else if (lim.mlockFuture && lim.rlimitMemlock != ~0ULL
        && (reqBytes > lim.rlimitMemlock || lim.mappedBytes > lim.rlimitMemlock - reqBytes)) {
        VICTORIOS_VERIFY_ASSERT(limRes == victorios::abi::kErrAgain);
    } else {
        VICTORIOS_VERIFY_ASSERT(limRes == 0LL);
    }

    uint64_t cursor          = __VERIFIER_nondet_ulong();
    const uint64_t curBefore = cursor;
    uint64_t vbase           = 0ULL;
    const int64_t bumpRes    = reserveMmapBumpAddress(cursor, reqBytes, vbase);
    if (bumpRes == 0LL) {
        VICTORIOS_VERIFY_ASSERT(reqBytes > 0ULL);
        VICTORIOS_VERIFY_ASSERT(vbase >= kUserMmapBase);
        VICTORIOS_VERIFY_ASSERT(vbase < kUserMmapLimit);
        VICTORIOS_VERIFY_ASSERT(cursor <= kUserMmapLimit);
        VICTORIOS_VERIFY_ASSERT(cursor - vbase == reqBytes);
    } else {
        VICTORIOS_VERIFY_ASSERT(cursor == curBefore);
    }
    const uint64_t effCursor = (curBefore == 0ULL) ? kUserMmapBase : curBefore;
    if ((reqBytes > 0ULL) && (effCursor >= kUserMmapBase) && (effCursor < kUserMmapLimit)
        && (reqBytes <= (kUserMmapLimit - effCursor))) {
        VICTORIOS_VERIFY_ASSERT(bumpRes == 0LL);
    }
}

/// @brief Verify VmMapShared parsing, VmCreateSharedCap slot bounds, and saturating unmap math.
static void verifySharedAndUnmap()
{
    const uint64_t mapLen     = __VERIFIER_nondet_ulong();
    const uint64_t protAndOff = __VERIFIER_nondet_ulong();
    VmMapSharedRequest req {};
    const int64_t parseRes = parseVmMapSharedArgs(mapLen, protAndOff, req);
    if (parseRes == 0LL) {
        VICTORIOS_VERIFY_ASSERT((req.protBits & 6ULL) != 6ULL);
        VICTORIOS_VERIFY_ASSERT((req.alignedBytes & (kPageSize4K - 1ULL)) == 0ULL);
        VICTORIOS_VERIFY_ASSERT(req.alignedBytes >= mapLen);
        VICTORIOS_VERIFY_ASSERT(req.pageCount * kPageSize4K == req.alignedBytes);
    }

    victorios::ipc::CNode cnode;
    const uint64_t badSlot = __VERIFIER_nondet_ulong();
    if (badSlot >= victorios::ipc::kCNodeSlots) {
        VICTORIOS_VERIFY_ASSERT(
            validateVmCreateSharedCapArgs(&cnode, kUserMmapBase, 1ULL, badSlot) == victorios::abi::kErrInvalidArg);
    }
    VICTORIOS_VERIFY_ASSERT(
        validateVmCreateSharedCapArgs(&cnode, kUserMmapBase, 1ULL, (1ULL << 32U)) == victorios::abi::kErrInvalidArg);
    VICTORIOS_VERIFY_ASSERT(validateVmCreateSharedCapArgs(&cnode, kUserMmapBase, 1ULL, 0ULL) == 0LL);

    const uint64_t curBytes      = __VERIFIER_nondet_ulong();
    const uint64_t unmappedPages = __VERIFIER_nondet_ulong();
    const uint64_t updated       = saturatingSubMappedBytes(curBytes, unmappedPages);
    VICTORIOS_VERIFY_ASSERT(updated <= curBytes);
    VICTORIOS_VERIFY_ASSERT(isProtectedVdsoAddress(kUserVdsoPageAddr));
    VICTORIOS_VERIFY_ASSERT(!isProtectedVdsoAddress(kUserMmapBase));
}

/// @brief Verify file-backed VMA registration and overflow-safe SIGSEGV/SIGBUS fault classification.
static void verifyFileVmaAndFault()
{
    victorios::sched::ThreadControlBlock badThr {};
    badThr.isUser         = true;
    const uint64_t vStart = __VERIFIER_nondet_ulong();
    const uint64_t vLen   = __VERIFIER_nondet_ulong();
    if (vStart >= kUserCanonicalLimit || vStart == 0ULL || vLen == 0ULL || vLen > (kUserCanonicalLimit - vStart)) {
        VICTORIOS_VERIFY_ASSERT(registerFileBackedVma(badThr, vStart, vLen, 4096ULL) == victorios::abi::kErrInvalidArg);
    }

    victorios::sched::ThreadControlBlock thr {};
    thr.isUser = true;
    VICTORIOS_VERIFY_ASSERT(registerFileBackedVma(thr, kUserMmapBase, 8192ULL, 100ULL) == 0LL);
    const PageFaultSignal busSig = classifyUserPageFault(thr, kUserMmapBase + 4096ULL, 0ULL);
    VICTORIOS_VERIFY_ASSERT(busSig.sigNum == victorios::sys::kSigNumBus);
    VICTORIOS_VERIFY_ASSERT(busSig.sigCode == 2);

    const PageFaultSignal segvSig = classifyUserPageFault(thr, kUserMmapBase + 16ULL, 1ULL);
    VICTORIOS_VERIFY_ASSERT(segvSig.sigNum == victorios::sys::kSigNumSegv);
    VICTORIOS_VERIFY_ASSERT(segvSig.sigCode == 2);
}

/// @brief Bounded model checking entry point for `include/victorios/mm/VmSyscallOps.hpp`.
/// @return Zero when every symbolic virtual-memory invariant holds.
int main()
{
    verifyLimitsAndBump();
    verifySharedAndUnmap();
    verifyFileVmaAndFault();
#ifdef VICTORIOS_BMC_VACUITY_PROBE
#if defined(CPROVER)
    __CPROVER_assert(0, "VANGUARD_VACUITY_PROBE");
#else
    __ESBMC_assert(0, "VANGUARD_VACUITY_PROBE");
#endif
#endif
    return 0;
}
