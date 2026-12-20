// @esbmc-extra-flags: --unwind 4
#include "victorios/mm/KernelHeap.hpp"

#include <stddef.h>
#include <stdint.h>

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

    // Uninitialized / failed heap rejects allocate() and deallocate() cleanly.
    VICTORIOS_VERIFY_ASSERT(heap.allocate(0U) == nullptr);
    VICTORIOS_VERIFY_ASSERT(heap.allocate(64U) == nullptr);
    VICTORIOS_VERIFY_ASSERT(!heap.deallocate(nullptr));

#ifdef VICTORIOS_BMC_VACUITY_PROBE
    VICTORIOS_VERIFY_ASSERT(false);
#endif

    return 0;
}
