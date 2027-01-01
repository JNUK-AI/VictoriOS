#include "victorios/sys/DispatchGuards.hpp"
#include "victorios/sys/InitSupervision.hpp"

#include <assert.h>
#include <stdint.h>

extern "C" {
/// @brief Symbolic 64-bit unsigned integer supplied by the model checker.
/// @return Nondeterministic 64-bit value.
uint64_t __VERIFIER_nondet_ulong(void);
/// @brief Symbolic 32-bit unsigned integer supplied by the model checker.
/// @return Nondeterministic 32-bit value.
uint32_t __VERIFIER_nondet_uint(void);
/// @brief Symbolic 16-bit unsigned integer supplied by the model checker.
/// @return Nondeterministic 16-bit value.
uint16_t __VERIFIER_nondet_ushort(void);
/// @brief Symbolic boolean integer supplied by the model checker.
/// @return Nondeterministic boolean value.
bool __VERIFIER_nondet_bool(void);
}

using namespace victorios::sys;

/// @brief Bounded model checking entry point for `DispatchGuards.hpp`.
/// @return Zero when every symbolic guard property holds.
int main()
{
    const bool isPosix = __VERIFIER_nondet_bool();
    const bool isRoot = __VERIFIER_nondet_bool();
    const bool targetIsUser = __VERIFIER_nondet_bool();
    const bool targetIsSysSrv = __VERIFIER_nondet_bool();
    const uint64_t callerTgid = __VERIFIER_nondet_ulong();
    const uint64_t targetTgid = __VERIFIER_nondet_ulong();
    if (!targetIsUser || targetIsSysSrv)
        assert(!canCallerTargetTid(isPosix, callerTgid, targetTgid, targetIsUser, targetIsSysSrv));
    if (!isPosix && callerTgid != targetTgid)
        assert(!canCallerTargetTid(false, callerTgid, targetTgid, true, false));

    assert(isStrictDescendantPath("/dir/sub/file", "/dir"));
    assert(!isStrictDescendantPath("/dir", "/dir"));
    assert(!isStrictDescendantPath("/dir2/sub", "/dir"));

    const uint64_t sz = __VERIFIER_nondet_ulong();
    const uint64_t prot = __VERIFIER_nondet_ulong();
    if ((prot & 6ULL) == 6ULL) {
        assert(!isValidVmMapRequest(sz, prot, 4096ULL));
        assert(!isValidVmProtectRequest(sz, prot, 4096ULL));
    }

    const uint32_t policy = __VERIFIER_nondet_uint();
    if (policy != 0U && !isRoot)
        assert(!isValidSchedulerPolicy(policy, false));

    const uint64_t shmLen = __VERIFIER_nondet_ulong();
    uint64_t pages = 0ULL;
    if (shmLen > 1024ULL * 4096ULL)
        assert(!computeShmBackingPages(shmLen, 1024ULL, pages));

    const uint32_t cPid = __VERIFIER_nondet_uint();
    const uint32_t tPid = __VERIFIER_nondet_uint();
    if (!isRoot && cPid != tPid)
        assert(!canAccessProcPid(cPid, tPid, false));

    if (!isRoot)
        assert(!canCreateSocketType(kDispatchSockRaw, false));

    const uint16_t port = __VERIFIER_nondet_ushort();
    if (!isRoot && port != 0U && port < kDispatchPrivilegedPortLimit)
        assert(!canBindInetPort(port, false));

    const uint64_t nCur = __VERIFIER_nondet_ulong();
    const uint64_t nMax = __VERIFIER_nondet_ulong();
    const uint64_t oMax = __VERIFIER_nondet_ulong();
    if (nCur > nMax || (!isRoot && nMax > oMax))
        assert(!canUpdateRlimit(nCur, nMax, oMax, isRoot));
    if (nCur > nMax || (!isPosix && nMax > oMax))
        assert(!canApplyKernelRlimit(nCur, nMax, oMax, isPosix));
    if ((prot & kVmProtSealRelro) != 0ULL && prot != (1ULL | kVmProtSealRelro))
        assert(!isValidVmProtectRequest(4096ULL, prot, 4096ULL));
    assert(isValidVmProtectRequest(4096ULL, 1ULL | kVmProtSealRelro, 4096ULL));

    const uint64_t rVaddr = __VERIFIER_nondet_ulong();
    const uint64_t rSize = __VERIFIER_nondet_ulong();
    uint64_t rStart = 0ULL;
    uint64_t rEnd = 0ULL;
    if (rSize > 0ULL && rVaddr > UINT64_MAX - rSize)
        assert(!computeRelroProtectionBounds(rVaddr, rSize, true, rStart, rEnd));

    assert(isPathWithinRoot("/jail/etc", "/jail"));
    assert(!isPathWithinRoot("/jail2/etc", "/jail"));

    const uint64_t fsBase = __VERIFIER_nondet_ulong();
    if (fsBase >= 0x0000800000000000ULL)
        assert(!isValidUserFsBase(fsBase, 0x0000800000000000ULL));

    const uint64_t excVec = __VERIFIER_nondet_ulong();
    int32_t outSig = 0;
    int32_t outCode = 0;
    const bool isFatalSys = (excVec == 2ULL) || (excVec == 8ULL) || (excVec == 18ULL);
    if ((excVec < 32ULL) && !isFatalSys) {
        assert(mapUserExceptionToSignal(excVec, outSig, outCode));
        assert(outSig > 0);
    } else {
        assert(!mapUserExceptionToSignal(excVec, outSig, outCode));
        assert((outSig == 0) && (outCode == 0));
    }

    InitSupervisor sup;
    assert(sup.registerService(1U, 1U, 2U));
    assert(sup.markStarted(1U, 10U));
    bool restart = false;
    uint64_t nextTick = 0ULL;
    const int64_t symExit = static_cast<int64_t>(__VERIFIER_nondet_ulong());
    assert(sup.recordExit(1U, symExit, 100ULL, restart, nextTick));
    if (symExit == 0LL) {
        assert(!restart);
        assert(sup.stateOf(1U) == ServiceState::Stopped);
    } else {
        assert(restart);
        assert(sup.stateOf(1U) == ServiceState::Restarting);
        assert(nextTick == 110ULL);
    }

#ifdef VICTORIOS_BMC_VACUITY_PROBE
#if defined(CPROVER)
    __CPROVER_assert(0, "VANGUARD_VACUITY_PROBE");
#else
    __ESBMC_assert(0, "VANGUARD_VACUITY_PROBE");
#endif
#endif
    return 0;
}
