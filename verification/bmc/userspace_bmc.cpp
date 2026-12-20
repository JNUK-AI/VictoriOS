#include "victorios/mm/UserSpace.hpp"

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

/// @brief Minimal 2-table PageFrameBackend for UserAddressSpace verification.
struct MockUserFrameBackend {
    /// @brief Kernel PML4 table buffer.
    alignas(4096) static inline uint64_t t0[victorios::mm::kTableEntryCount] { };
    /// @brief User PML4 table buffer.
    alignas(4096) static inline uint64_t t1[victorios::mm::kTableEntryCount] { };
    /// @brief Allocation counter across the two synthetic tables.
    size_t nextIndex { 0U };

    /// @brief Allocate a zeroed synthetic table frame.
    /// @return Synthetic physical address or zero when exhausted.
    uint64_t allocateZeroedFrame() noexcept
    {
        if (nextIndex >= 2U)
            return 0ULL;
        const size_t idx = nextIndex++;
        return static_cast<uint64_t>(idx + 1U) * victorios::mm::kPageSize4K;
    }

    /// @brief Release a synthetic table frame.
    /// @param phys Synthetic physical address.
    /// @return True when address belongs to this backend.
    bool freeFrame(uint64_t phys) noexcept
    {
        return phys == 0x1000ULL || phys == 0x2000ULL;
    }

    /// @brief Translate synthetic physical address to host table buffer.
    /// @param phys Synthetic physical address.
    /// @return Pointer to table buffer or nullptr when unknown.
    void* physToVirt(uint64_t phys) noexcept
    {
        if (phys == 0x1000ULL)
            return t0;
        if (phys == 0x2000ULL)
            return t1;
        return nullptr;
    }
};

/// @brief Bounded model checking entry point for UserSpace.hpp.
/// @return Zero when every assertion holds.
int main()
{
    MockUserFrameBackend backend;
    victorios::mm::UserAddressSpace<MockUserFrameBackend> space(backend);

    const uint64_t kernelPml4 = backend.allocateZeroedFrame();
    VICTORIOS_VERIFY_ASSERT(kernelPml4 == 0x1000ULL);
    MockUserFrameBackend::t0[victorios::mm::kKernelPml4StartIndex] = 0xDEAD0003ULL;

    // Null kernel PML4 must fail closed.
    VICTORIOS_VERIFY_ASSERT(space.create(0ULL) == 0ULL);

    const uint64_t userPml4 = space.create(kernelPml4);
    VICTORIOS_VERIFY_ASSERT(userPml4 == 0x2000ULL);
    VICTORIOS_VERIFY_ASSERT(MockUserFrameBackend::t1[0] == 0ULL);
    VICTORIOS_VERIFY_ASSERT(
        MockUserFrameBackend::t1[victorios::mm::kKernelPml4StartIndex] == 0xDEAD0003ULL);

    // Invalid stack requests fail closed.
    VICTORIOS_VERIFY_ASSERT(!space.mapUserStack(0ULL, victorios::mm::kUserStackTop, 1U));
    VICTORIOS_VERIFY_ASSERT(!space.mapUserStack(userPml4, victorios::mm::kUserStackTop, 0U));
    VICTORIOS_VERIFY_ASSERT(!space.mapUserStack(userPml4, 0x1001ULL, 1U));
    VICTORIOS_VERIFY_ASSERT(!space.mapUserStack(userPml4, victorios::mm::kUserCanonicalLimit + 0x1000ULL, 1U));

#ifdef VICTORIOS_BMC_VACUITY_PROBE
    VICTORIOS_VERIFY_ASSERT(false);
#endif

    return 0;
}
