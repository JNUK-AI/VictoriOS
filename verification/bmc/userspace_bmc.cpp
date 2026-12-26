// @esbmc-extra-flags: --unsigned-overflow-check
#include "victorios/elf/UserElfLoader.hpp"
#include "victorios/mm/SharedRegion.hpp"
#include "victorios/mm/UserSpace.hpp"

#include <stddef.h>
#include <stdint.h>

extern "C" {
/// @brief Symbolic unsigned 32-bit integer supplied by the model checker.
/// @return Nondeterministic 32-bit value.
uint32_t __VERIFIER_nondet_uint(void);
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

    /// @brief Retain a synthetic frame (always succeeds for in-range frames).
    /// @param phys Synthetic physical address.
    /// @return True when address belongs to this backend.
    bool retainFrame(uint64_t phys) noexcept
    {
        return phys == 0x1000ULL || phys == 0x2000ULL;
    }

    /// @brief Return reference count for a synthetic frame.
    /// @param phys Synthetic physical address.
    /// @return Constant `1` for valid frames or `0` otherwise.
    uint16_t frameRefCount(uint64_t phys) const noexcept
    {
        return (phys == 0x1000ULL || phys == 0x2000ULL) ? 1U : 0U;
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

/// @brief Bounded model checking entry point for UserSpace.hpp and SharedRegion.hpp.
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
    victorios::elf::UserElfLoader<MockUserFrameBackend> elfLoader(backend);
    uint64_t dummyEntry = 0ULL;
    VICTORIOS_VERIFY_ASSERT(!elfLoader.loadElf64(0ULL, {}, dummyEntry));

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

    // SharedRegionTable enforces monotonic non-reused IDs.
    victorios::mm::SharedRegionTable<2U, 4U> table;
    const uint64_t frames[1] { 0x1000ULL };
    uint64_t id0 = 0ULL;
    uint64_t id1 = 0ULL;
    VICTORIOS_VERIFY_ASSERT(table.createFromPages(frames, 1U, id0));
    VICTORIOS_VERIFY_ASSERT(table.find(id0) != nullptr);
    VICTORIOS_VERIFY_ASSERT(table.destroy(id0, backend));
    VICTORIOS_VERIFY_ASSERT(table.find(id0) == nullptr);
    VICTORIOS_VERIFY_ASSERT(table.createFromPages(frames, 1U, id1));
    VICTORIOS_VERIFY_ASSERT(id1 != id0);

    // Symbolic W^X rejection on protectRegion for any write+exec or invalid prot bit.
    const uint32_t symProt = __VERIFIER_nondet_uint();
    if ((symProt & ~7U) != 0U || ((symProt & 2U) != 0U && (symProt & 4U) != 0U)) {
        VICTORIOS_VERIFY_ASSERT(
            !space.protectRegion(userPml4, victorios::mm::kUserMmapBase, victorios::mm::kPageSize4K, symProt));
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
