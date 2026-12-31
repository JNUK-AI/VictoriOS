// @esbmc-extra-flags: --unsigned-overflow-check
#include "victorios/mm/PageTable.hpp"

#include <stddef.h>
#include <stdint.h>

extern "C" {
/// @brief Symbolic unsigned 64-bit integer supplied by the model checker.
/// @return Nondeterministic 64-bit value.
uint64_t __VERIFIER_nondet_ulong(void);
}

extern "C" void __ESBMC_assume(bool);
extern "C" void __ESBMC_assert(bool, const char*);
/// @brief Constrain symbolic execution to paths where condition holds.
#define VICTORIOS_VERIFY_ASSUME(condition) __ESBMC_assume(static_cast<bool>(condition))
/// @brief Assert that condition holds on every feasible execution path.
#define VICTORIOS_VERIFY_ASSERT(condition) __ESBMC_assert(static_cast<bool>(condition), #condition)

/// @brief Minimal fixed-pool PageFrameBackend for bounded model checking.
struct MockFrameBackend {
    /// @brief Maximum number of synthetic 4 KiB page-table frames.
    static constexpr size_t kPoolSize = 7U;
    /// @brief Separate 1D table buffers to avoid 2D array pointer-aliasing blowup in Z3.
    alignas(4096) static inline uint64_t t0[victorios::mm::kTableEntryCount] {};
    /// @brief Synthetic page-table frame 1.
    alignas(4096) static inline uint64_t t1[victorios::mm::kTableEntryCount] {};
    /// @brief Synthetic page-table frame 2.
    alignas(4096) static inline uint64_t t2[victorios::mm::kTableEntryCount] {};
    /// @brief Synthetic page-table frame 3.
    alignas(4096) static inline uint64_t t3[victorios::mm::kTableEntryCount] {};
    /// @brief Synthetic page-table frame 4.
    alignas(4096) static inline uint64_t t4[victorios::mm::kTableEntryCount] {};
    /// @brief Synthetic page-table frame 5.
    alignas(4096) static inline uint64_t t5[victorios::mm::kTableEntryCount] {};
    /// @brief Synthetic page-table frame 6.
    alignas(4096) static inline uint64_t t6[victorios::mm::kTableEntryCount] {};
    /// @brief Bump allocation cursor inside the pool.
    size_t nextIndex { 0U };

    /// @brief Allocate one zeroed synthetic page-table frame.
    /// @return Synthetic 4 KiB-aligned non-zero physical address, or zero on exhaustion.
    uint64_t allocateZeroedFrame() noexcept
    {
        if (nextIndex >= kPoolSize)
            return 0ULL;
        const size_t idx = nextIndex++;
        return static_cast<uint64_t>(idx + 1U) * victorios::mm::kPageSize4K;
    }

    /// @brief Release a synthetic page-table frame.
    /// @param phys Synthetic physical address to validate.
    /// @return True when phys belongs to this pool.
    bool freeFrame(uint64_t phys) noexcept
    {
        const size_t idx = static_cast<size_t>(phys / victorios::mm::kPageSize4K);
        return idx >= 1U && idx <= kPoolSize;
    }

    /// @brief Translate a synthetic physical address to its host table buffer.
    /// @param phys Synthetic 4 KiB-aligned physical address.
    /// @return Pointer to the matching table array, or nullptr when out of range.
    void* physToVirt(uint64_t phys) noexcept
    {
        const size_t idx = static_cast<size_t>(phys / victorios::mm::kPageSize4K);
        switch (idx) {
        case 1U:
            return t0;
        case 2U:
            return t1;
        case 3U:
            return t2;
        case 4U:
            return t3;
        case 5U:
            return t4;
        case 6U:
            return t5;
        case 7U:
            return t6;
        default:
            return nullptr;
        }
    }
};

/// @brief Verify symbolic 4 KiB map, translate, flags preservation, and unmap.
static void verifyPageTableMapUnmap()
{
    MockFrameBackend backend;
    victorios::mm::PageTableMapper<MockFrameBackend> mapper(backend);

    const uint64_t pml4Phys = backend.allocateZeroedFrame();
    VICTORIOS_VERIFY_ASSERT(pml4Phys != 0ULL);

    // Reject null PML4 and unaligned addresses.
    VICTORIOS_VERIFY_ASSERT(!mapper.mapPage4K(0ULL, 0x400000ULL, 0x100000ULL, victorios::mm::kFlagUser));
    VICTORIOS_VERIFY_ASSERT(!mapper.mapPage4K(pml4Phys, 0x400001ULL, 0x100000ULL, victorios::mm::kFlagUser));
    VICTORIOS_VERIFY_ASSERT(!mapper.mapPage4K(pml4Phys, 0x400000ULL, 0x100001ULL, victorios::mm::kFlagUser));

    const uint64_t phys     = 0x0000000000200000ULL;
    const uint64_t codePhys = 0x0000000000300000ULL;

    const uint64_t rwNxFlags = victorios::mm::kFlagUser | victorios::mm::kFlagWritable | victorios::mm::kFlagNoExecute;

    const uint64_t virt = 0x0000200000401000ULL;
    VICTORIOS_VERIFY_ASSERT(mapper.mapPage4K(pml4Phys, virt, phys, rwNxFlags));

    uint64_t resolved = 0ULL;
    uint64_t outFlags = 0ULL;
    VICTORIOS_VERIFY_ASSERT(mapper.translate(pml4Phys, virt, resolved, outFlags));
    VICTORIOS_VERIFY_ASSERT(resolved == phys);
    VICTORIOS_VERIFY_ASSERT((outFlags & rwNxFlags) == rwNxFlags);
    VICTORIOS_VERIFY_ASSERT((outFlags & victorios::mm::kFlagPresent) != 0ULL);

    uint64_t unmappedPhys = 0ULL;
    VICTORIOS_VERIFY_ASSERT(mapper.unmapPage4KAndGetPhys(pml4Phys, virt, unmappedPhys));
    VICTORIOS_VERIFY_ASSERT(unmappedPhys == phys);
    VICTORIOS_VERIFY_ASSERT(!mapper.translate(pml4Phys, virt, resolved, outFlags));

    // Also verify RX code mapping stays non-writable (W^X).
    const uint64_t codeVirt = 0x0000000000400000ULL;
    VICTORIOS_VERIFY_ASSERT(mapper.mapPage4K(pml4Phys, codeVirt, codePhys, victorios::mm::kFlagUser));
    VICTORIOS_VERIFY_ASSERT(mapper.translate(pml4Phys, codeVirt, resolved, outFlags));
    VICTORIOS_VERIFY_ASSERT(resolved == codePhys);
    VICTORIOS_VERIFY_ASSERT((outFlags & victorios::mm::kFlagWritable) == 0ULL);

    // Verify PROT_NONE leaves are cleared cleanly by clearLeaf4KAndGetPhys.
    VICTORIOS_VERIFY_ASSERT(mapper.updateLeaf4KFlags(
        pml4Phys, codeVirt, codePhys, victorios::mm::kFlagUser | victorios::mm::kFlagNoExecute));
    VICTORIOS_VERIFY_ASSERT(!mapper.translate(pml4Phys, codeVirt, resolved, outFlags));
    uint64_t clearedPhys  = 0ULL;
    uint64_t clearedFlags = 0ULL;
    VICTORIOS_VERIFY_ASSERT(mapper.clearLeaf4KAndGetPhys(pml4Phys, codeVirt, clearedPhys, clearedFlags));
    VICTORIOS_VERIFY_ASSERT(clearedPhys == codePhys);
    VICTORIOS_VERIFY_ASSERT((clearedFlags & victorios::mm::kFlagPresent) == 0ULL);

    // Symbolic W^X and non-canonical 48-bit rejection (placed last to keep table SSA guards clean).
    const uint64_t symFlags = __VERIFIER_nondet_ulong();
    const bool rwxAttempt
        = ((symFlags & victorios::mm::kFlagWritable) != 0ULL) && ((symFlags & victorios::mm::kFlagNoExecute) == 0ULL);
    if (rwxAttempt)
        VICTORIOS_VERIFY_ASSERT(!mapper.mapPage4K(pml4Phys, 0x400000ULL, 0x100000ULL, symFlags));
    VICTORIOS_VERIFY_ASSERT(!mapper.mapPage4K(pml4Phys, 0x0000800000000000ULL, 0x100000ULL, victorios::mm::kFlagUser));
    VICTORIOS_VERIFY_ASSERT(
        !mapper.mapPage4K(pml4Phys, 0xFFFF7FFFFFFFE000ULL, 0x100000ULL, victorios::mm::kFlagNoExecute));
    VICTORIOS_VERIFY_ASSERT(
        !mapper.mapPage2M(pml4Phys, 0x0000800000000000ULL, 0x200000ULL, victorios::mm::kFlagNoExecute));
}

/// @brief Bounded model checking entry point for PageTable.hpp.
/// @return Zero when every assertion holds.
int main()
{
    verifyPageTableMapUnmap();
    uint64_t pkuPte = victorios::mm::encodeShadowStackPte(0x2000ULL, true);
    VICTORIOS_VERIFY_ASSERT((pkuPte & victorios::mm::kFlagWritable) == 0ULL);
    VICTORIOS_VERIFY_ASSERT(victorios::mm::encodePkuKeyPte(pkuPte, 5U));
    VICTORIOS_VERIFY_ASSERT(!victorios::mm::encodePkuKeyPte(pkuPte, 16U));
    VICTORIOS_VERIFY_ASSERT(
        (victorios::mm::maskL1tfNonPresentPte(0x2000ULL) & victorios::mm::kPageAddressMask) == 0ULL);

#ifdef VICTORIOS_BMC_VACUITY_PROBE
#if defined(CPROVER)
    __CPROVER_assert(0, "VANGUARD_VACUITY_PROBE");
#else
    __ESBMC_assert(0, "VANGUARD_VACUITY_PROBE");
#endif
#endif

    return 0;
}
