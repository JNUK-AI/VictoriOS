// @esbmc-extra-flags: --unwind 6 --unsigned-overflow-check
#include "victorios/mm/KernelHeap.hpp"
#include "victorios/mm/Zeroize.hpp"

#include <stddef.h>
#include <stdint.h>

extern "C" uint64_t __VERIFIER_nondet_ulong(void);
extern "C" void __ESBMC_assume(bool);
extern "C" void __ESBMC_assert(bool, const char*);

/// @brief Fail-closed HeapPageProvider rejecting expansion requests for bounded model checking.
struct FailClosedHeapProvider {
    /// @brief Count of page expansion attempts observed.
    size_t attempts { 0U };
    /// @brief Count of page rollback calls observed.
    size_t unmapCount { 0U };

    /// @brief Reject every heap expansion request to verify fail-closed behaviour.
    /// @param virtualAddress Candidate virtual page address.
    /// @return Always false.
    bool mapHeapPage(uint64_t virtualAddress) noexcept
    {
        (void)virtualAddress;
        ++attempts;
        return false;
    }

    /// @brief Record page rollback invocations.
    /// @param virtualAddress Virtual page address released during rollback.
    void unmapHeapPage(uint64_t virtualAddress) noexcept
    {
        (void)virtualAddress;
        ++unmapCount;
    }
};

/// @brief Bounded model checking entry point for KernelHeap.hpp fail-closed boundaries.
/// @return Zero when every assertion holds.
int main()
{
    FailClosedHeapProvider provider;
    victorios::mm::KernelHeap<FailClosedHeapProvider> heap(provider);

    // Reject invalid initialization parameters without invoking the provider.
    __ESBMC_assert(!heap.initialize(0ULL, 1U), "reject null base");
    __ESBMC_assert(!heap.initialize(0x1001ULL, 1U), "reject unaligned base");
    __ESBMC_assert(!heap.initialize(0xFFFF900000000000ULL, 0U), "reject zero maxPages");
    __ESBMC_assert(provider.attempts == 0U, "no map attempts on invalid init");

    // Exhausted provider fails closed on initialize() without leaking state.
    __ESBMC_assert(!heap.initialize(0xFFFF900000000000ULL, 4U), "fail closed on exhausted provider");
    __ESBMC_assert(provider.attempts == 1U, "single map attempt on failed init");
    __ESBMC_assert(provider.unmapCount == 0U, "no unmap needed when first page fails");
    __ESBMC_assert(heap.mappedPages() == 0U, "zero mappedPages after failed init");

    // Uninitialized / failed heap rejects symbolic allocate() including SIZE_MAX wraparound.
    const size_t hugeReq = static_cast<size_t>(__VERIFIER_nondet_ulong());
    __ESBMC_assume(hugeReq > (SIZE_MAX - 15U));
    __ESBMC_assert(heap.allocate(hugeReq) == nullptr, "reject size wraparound");

    const size_t symReq = static_cast<size_t>(__VERIFIER_nondet_ulong());
    __ESBMC_assert(heap.allocate(symReq) == nullptr, "reject allocate when uninitialized");
    __ESBMC_assert(!heap.deallocate(nullptr), "reject null deallocate");

    // Verify zeroizeBytes scrubs arbitrary symbolic payloads completely.
    uint8_t scrub[4] {};
    const uint64_t pat = __VERIFIER_nondet_ulong();
    scrub[0]           = static_cast<uint8_t>(pat & 0xFFU);
    scrub[1]           = static_cast<uint8_t>((pat >> 8U) & 0xFFU);
    scrub[2]           = static_cast<uint8_t>((pat >> 16U) & 0xFFU);
    scrub[3]           = static_cast<uint8_t>((pat >> 24U) & 0xFFU);
    victorios::mm::zeroizeBytes(scrub, sizeof(scrub));
    __ESBMC_assert(
        (scrub[0] == 0U) && (scrub[1] == 0U) && (scrub[2] == 0U) && (scrub[3] == 0U), "zeroizeBytes clears payload");

#ifdef VICTORIOS_BMC_VACUITY_PROBE
#if defined(CPROVER)
    __CPROVER_assert(0, "VANGUARD_VACUITY_PROBE");
#else
    __ESBMC_assert(0, "VANGUARD_VACUITY_PROBE");
#endif
#endif

    return 0;
}
