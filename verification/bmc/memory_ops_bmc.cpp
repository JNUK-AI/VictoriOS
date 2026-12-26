// @esbmc-extra-flags: --unwind 12
#include "victorios/mm/MemoryPrimitives.hpp"

#include <stddef.h>
#include <stdint.h>

extern "C" uint8_t __VERIFIER_nondet_uchar(void);
extern "C" void __ESBMC_assume(bool);
extern "C" void __ESBMC_assert(bool, const char*);

/// @brief Bounded model checking entry point for MemoryPrimitives.hpp (`VICTORIOS-SEC-MEM-001-03`).
/// @return Zero when every assertion holds.
int main()
{
    constexpr size_t kBufLen = 8U;
    uint8_t src[kBufLen] {};
    uint8_t dst[kBufLen] {};
    for (size_t i = 0U; i < kBufLen; ++i) {
        src[i] = __VERIFIER_nondet_uchar();
    }

    const size_t copyLen = static_cast<size_t>(__VERIFIER_nondet_uchar());
    __ESBMC_assume(copyLen <= kBufLen);
    __ESBMC_assert(victorios::mm::memCopyBytes(dst, src, copyLen) == dst, "memCopyBytes returns dst");
    __ESBMC_assert(victorios::mm::memCmpBytes(dst, src, copyLen) == 0, "memCopyBytes matches src");

    // Overlapping memMoveBytes check across symbolic dstOff, srcOff, and moveLen.
    uint8_t work[kBufLen] {};
    uint8_t snap[kBufLen] {};
    for (size_t i = 0U; i < kBufLen; ++i) {
        work[i] = src[i];
        snap[i] = src[i];
    }
    const size_t srcOff  = static_cast<size_t>(__VERIFIER_nondet_uchar());
    const size_t dstOff  = static_cast<size_t>(__VERIFIER_nondet_uchar());
    const size_t moveLen = static_cast<size_t>(__VERIFIER_nondet_uchar());
    __ESBMC_assume((srcOff <= kBufLen) && (dstOff <= kBufLen));
    __ESBMC_assume((moveLen <= (kBufLen - srcOff)) && (moveLen <= (kBufLen - dstOff)));
    __ESBMC_assert(victorios::mm::memMoveBytes(work + dstOff, work + srcOff, moveLen) == (work + dstOff),
        "memMoveBytes returns dst");
    for (size_t i = 0U; i < moveLen; ++i) {
        __ESBMC_assert(work[dstOff + i] == snap[srcOff + i], "memMoveBytes preserves overlapping bytes");
    }

    // Symbolic memSetBytes check.
    const uint8_t fill = __VERIFIER_nondet_uchar();
    __ESBMC_assert(victorios::mm::memSetBytes(dst, static_cast<int>(fill), copyLen) == dst, "memSetBytes returns dst");
    for (size_t i = 0U; i < copyLen; ++i) {
        __ESBMC_assert(dst[i] == fill, "memSetBytes writes fill byte");
    }

    // Unsigned lexicographical memCmpBytes sign check.
    uint8_t a[2] { __VERIFIER_nondet_uchar(), __VERIFIER_nondet_uchar() };
    uint8_t b[2] { __VERIFIER_nondet_uchar(), __VERIFIER_nondet_uchar() };
    const int cmp = victorios::mm::memCmpBytes(a, b, 2U);
    if (a[0] < b[0]) {
        __ESBMC_assert(cmp < 0, "memCmpBytes unsigned less at index 0");
    } else if (a[0] > b[0]) {
        __ESBMC_assert(cmp > 0, "memCmpBytes unsigned greater at index 0");
    } else if (a[1] < b[1]) {
        __ESBMC_assert(cmp < 0, "memCmpBytes unsigned less at index 1");
    } else if (a[1] > b[1]) {
        __ESBMC_assert(cmp > 0, "memCmpBytes unsigned greater at index 1");
    } else {
        __ESBMC_assert(cmp == 0, "memCmpBytes equal");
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
