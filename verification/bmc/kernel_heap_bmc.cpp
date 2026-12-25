// @esbmc-extra-flags: --unwind 6
#include "victorios/mm/KernelHeap.hpp"
#include "victorios/mm/Zeroize.hpp"

#include <stddef.h>
#include <stdint.h>

extern "C" uint64_t __VERIFIER_nondet_ulong(void);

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

/// @brief Fail-closed HeapPageProvider rejecting expansion requests for bounded model checking.
struct FailClosedHeapProvider {
    /// @brief Count of page expansion attempts observed.
    size_t attempts { 0U };

    /// @brief Reject every heap expansion request to verify fail-closed rollback.
    /// @param virtualAddress Candidate virtual page address.
    /// @return Always false.
    bool mapHeapPage(uint64_t virtualAddress) noexcept
    {
        (void)virtualAddress;
        ++attempts;
        return false;
    }
};

/// @brief Bounded model checking entry point for KernelHeap.hpp fail-closed boundaries.
/// @return Zero when every assertion holds.
int main()
{
    FailClosedHeapProvider provider;
    victorios::mm::KernelHeap<FailClosedHeapProvider> heap(provider);

    // Reject invalid initialization parameters without invoking the provider.
    VICTORIOS_VERIFY_ASSERT(!heap.initialize(0ULL, 1U));
    VICTORIOS_VERIFY_ASSERT(!heap.initialize(0x1001ULL, 1U));
    VICTORIOS_VERIFY_ASSERT(!heap.initialize(0xFFFF900000000000ULL, 0U));
    VICTORIOS_VERIFY_ASSERT(provider.attempts == 0U);

    // Exhausted provider fails closed on initialize() without leaking state.
    VICTORIOS_VERIFY_ASSERT(!heap.initialize(0xFFFF900000000000ULL, 4U));
    VICTORIOS_VERIFY_ASSERT(provider.attempts == 1U);

    // Uninitialized / failed heap rejects symbolic allocate() and deallocate() cleanly.
    const size_t symReq = static_cast<size_t>(__VERIFIER_nondet_ulong());
    VICTORIOS_VERIFY_ASSERT(heap.allocate(symReq) == nullptr);
    VICTORIOS_VERIFY_ASSERT(!heap.deallocate(nullptr));

    // Verify zeroizeBytes scrubs arbitrary symbolic payloads completely.
    uint8_t scrub[4] { };
    const uint64_t pat = __VERIFIER_nondet_ulong();
    scrub[0] = static_cast<uint8_t>(pat & 0xFFU);
    scrub[1] = static_cast<uint8_t>((pat >> 8U) & 0xFFU);
    scrub[2] = static_cast<uint8_t>((pat >> 16U) & 0xFFU);
    scrub[3] = static_cast<uint8_t>((pat >> 24U) & 0xFFU);
    victorios::mm::zeroizeBytes(scrub, sizeof(scrub));
    VICTORIOS_VERIFY_ASSERT(scrub[0] == 0U && scrub[1] == 0U && scrub[2] == 0U && scrub[3] == 0U);

#ifdef VICTORIOS_BMC_VACUITY_PROBE
#if defined(CPROVER)
    __CPROVER_assert(0, "VANGUARD_VACUITY_PROBE");
#else
    __ESBMC_assert(0, "VANGUARD_VACUITY_PROBE");
#endif
#endif

    return 0;
}
