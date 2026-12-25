#include "victorios/abi/Syscall.hpp"

#include <stddef.h>
#include <stdint.h>

extern "C" {
/// @brief Symbolic unsigned 16-bit integer supplied by the model checker.
/// @return Nondeterministic 16-bit value.
uint16_t __VERIFIER_nondet_ushort(void);

/// @brief Symbolic unsigned 64-bit integer supplied by the model checker.
/// @return Nondeterministic 64-bit value.
uint64_t __VERIFIER_nondet_ulong(void);
}

#if defined(__ESBMC__)
extern "C" void __VERIFIER_assume(int condition);
extern "C" void __VERIFIER_assert(int condition);
/// @brief Constrain symbolic execution to paths where condition holds.
#define VICTORIOS_VERIFY_ASSUME(condition) __VERIFIER_assume(condition)
/// @brief Assert that condition holds on every feasible execution path.
#define VICTORIOS_VERIFY_ASSERT(condition) __VERIFIER_assert(condition)
#elif defined(CPROVER)
/// @brief Constrain symbolic execution to paths where condition holds.
#define VICTORIOS_VERIFY_ASSUME(condition) __CPROVER_assume(condition)
/// @brief Assert that condition holds on every feasible execution path.
#define VICTORIOS_VERIFY_ASSERT(condition) __CPROVER_assert((condition), #condition)
#else
#include <assert.h>
/// @brief Constrain symbolic execution to paths where condition holds.
#define VICTORIOS_VERIFY_ASSUME(condition) \
    do {                                   \
        if (!(condition))                  \
            return;                        \
    } while (0)
/// @brief Assert that condition holds on every feasible execution path.
#define VICTORIOS_VERIFY_ASSERT(condition) assert(condition)
#endif

/// @brief Verify canonical user address checks and overflow-free buffer bounds.
static void verifyUserBounds()
{
    const uint64_t addr = __VERIFIER_nondet_ulong();
    const bool canonical = victorios::abi::isCanonicalUserAddress(addr);
    VICTORIOS_VERIFY_ASSERT(
        canonical == (addr != 0ULL && addr <= 0x00007FFFFFFFFFFFULL));

    const uint64_t base = __VERIFIER_nondet_ulong();
    const uint64_t length = __VERIFIER_nondet_ulong();
    const uint64_t maxBytes = __VERIFIER_nondet_ulong();
    if (victorios::abi::isValidUserRange(base, length, maxBytes)) {
        VICTORIOS_VERIFY_ASSERT(base != 0ULL);
        VICTORIOS_VERIFY_ASSERT(length != 0ULL);
        VICTORIOS_VERIFY_ASSERT(length <= maxBytes);
        VICTORIOS_VERIFY_ASSERT(base + length >= base);
        VICTORIOS_VERIFY_ASSERT(base + length <= victorios::mm::kUserCanonicalLimit);
    }

    if (victorios::abi::isValidUserBuffer(base, length)) {
        VICTORIOS_VERIFY_ASSERT(length <= victorios::abi::kMaxDebugWriteBytes);
        VICTORIOS_VERIFY_ASSERT(base + length <= victorios::mm::kUserCanonicalLimit);
    }
}

/// @brief Verify IA32_STAR MSR encoding and ABI layout constants.
static void verifyStarAndLayout()
{
    const uint16_t kernelCs = __VERIFIER_nondet_ushort();
    const uint16_t sysretBase = __VERIFIER_nondet_ushort();
    const uint64_t star = victorios::abi::encodeStarMsr(kernelCs, sysretBase);
    VICTORIOS_VERIFY_ASSERT((star & 0xFFFFFFFFULL) == 0ULL);
    VICTORIOS_VERIFY_ASSERT(static_cast<uint16_t>((star >> 32U) & 0xFFFFULL) == kernelCs);
    VICTORIOS_VERIFY_ASSERT(static_cast<uint16_t>((star >> 48U) & 0xFFFFULL) == sysretBase);

    VICTORIOS_VERIFY_ASSERT(sizeof(victorios::abi::SyscallFrame) == 128U);
    VICTORIOS_VERIFY_ASSERT(offsetof(victorios::abi::PerCpuData, kernelRsp) == 0U);
    VICTORIOS_VERIFY_ASSERT(offsetof(victorios::abi::PerCpuData, userRspScratch) == 8U);
    VICTORIOS_VERIFY_ASSERT(victorios::abi::kFmaskValue == 0x0000000000047700ULL);
    VICTORIOS_VERIFY_ASSERT((victorios::abi::kUserRflagsMask & 0x47100ULL) == 0ULL);
    VICTORIOS_VERIFY_ASSERT(victorios::abi::kUserRflagsForced == 0x0000000000000202ULL);
}

/// @brief Bounded model checking entry point for Syscall.hpp.
/// @return Zero when every assertion holds.
int main()
{
    verifyUserBounds();
    verifyStarAndLayout();

#ifdef VICTORIOS_BMC_VACUITY_PROBE
#if defined(CPROVER)
    __CPROVER_assert(0, "VANGUARD_VACUITY_PROBE");
#else
    __ESBMC_assert(0, "VANGUARD_VACUITY_PROBE");
#endif
#endif

    return 0;
}
