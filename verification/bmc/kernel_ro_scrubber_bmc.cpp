// @esbmc-no-irep2-adjust
// @esbmc-extra-flags: --unsigned-overflow-check
#include "victorios/mm/KernelRoScrubber.hpp"

#include <stddef.h>
#include <stdint.h>

extern "C" uint64_t __VERIFIER_nondet_uint64(void);
extern "C" uint32_t __VERIFIER_nondet_uint(void);

#if defined(__ESBMC__)
extern "C" void __VERIFIER_assert(int condition);
#define VICTORIOS_VERIFY_ASSERT(condition) __VERIFIER_assert(condition)
#elif defined(CPROVER)
#define VICTORIOS_VERIFY_ASSERT(condition) __CPROVER_assert((condition), #condition)
#else
#include <assert.h>
#define VICTORIOS_VERIFY_ASSERT(condition) assert(condition)
#endif

/// @brief Bounded model checking entry point for KernelRoScrubber.hpp.
/// @return Zero when every assertion holds.
int main()
{
    victorios::mm::KernelRoScrubber<4U, victorios::mm::NullCacheFlushPolicy, 1U> scrubber {};
    uint64_t page[1] { 0x1122334455667788ULL };

    const uint64_t symAddr = __VERIFIER_nondet_uint64();
    const bool registered  = scrubber.registerPage(symAddr, page);
    if ((symAddr == 0ULL) || ((symAddr & 0xFFFULL) != 0ULL)) {
        VICTORIOS_VERIFY_ASSERT(!registered);
        VICTORIOS_VERIFY_ASSERT(scrubber.pageCount() == 0U);
        VICTORIOS_VERIFY_ASSERT(scrubber.nextCursor() == 4U);
    } else {
        VICTORIOS_VERIFY_ASSERT(registered);
        VICTORIOS_VERIFY_ASSERT(scrubber.pageCount() == 1U);
        VICTORIOS_VERIFY_ASSERT(scrubber.verifySlot(0U, page, true));
        VICTORIOS_VERIFY_ASSERT(scrubber.nextCursor() == 0U);
        VICTORIOS_VERIFY_ASSERT(scrubber.nextCursor() == 0U);

        // Bounded symbolic bit flip keeps ESBMC Z3 fast (universal CRC-32C proof lives in edac_codecs_proof.py).
        const uint32_t bitIdx = __VERIFIER_nondet_uint() & 3U;
        page[0] ^= (1ULL << bitIdx);
        VICTORIOS_VERIFY_ASSERT(!scrubber.verifySlot(0U, page, true));
        VICTORIOS_VERIFY_ASSERT(scrubber.mismatchCount() == 1ULL);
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
