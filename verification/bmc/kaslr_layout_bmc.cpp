#include "victorios/boot/KaslrLayout.hpp"

#include <assert.h>
#include <stdint.h>

extern "C" unsigned char __VERIFIER_nondet_uchar();

int main()
{
    const uint8_t entropy[32] { 0xA1U, 0xB2U, 0xC3U, 0xD4U, 0xE5U, 0xF6U };
    const uint64_t sizes[victorios::boot::kKaslrSectionCount] { 8192ULL, 4096ULL, 4096ULL, 12288ULL };
    victorios::boot::KaslrSectionMap map {};
    assert(!victorios::boot::verifyNoSectionOverlap(map));
    assert(victorios::boot::deriveKaslrOffsets(entropy, sizes, map));
    assert(victorios::boot::verifyNoSectionOverlap(map));

    // Reject zero-sized section or null input.
    const uint64_t badSizes[victorios::boot::kKaslrSectionCount] { 0ULL, 4096ULL, 4096ULL, 4096ULL };
    assert(!victorios::boot::deriveKaslrOffsets(entropy, badSizes, map));
    assert(!victorios::boot::deriveKaslrOffsets(nullptr, sizes, map));

    // Symbolic overlap check: identical offsets always fail verification.
    victorios::boot::KaslrSectionMap overlap {};
    overlap.valid      = true;
    const uint64_t off = static_cast<uint64_t>(__VERIFIER_nondet_uchar() % 8U) * victorios::boot::kKaslrPageAlign;
    for (size_t i = 0U; i < victorios::boot::kKaslrSectionCount; ++i) {
        overlap.offsets[i] = off;
        overlap.sizes[i]   = victorios::boot::kKaslrPageAlign;
    }
    assert(!victorios::boot::verifyNoSectionOverlap(overlap));

#ifdef VICTORIOS_BMC_VACUITY_PROBE
#if defined(CPROVER)
    __CPROVER_assert(0, "VANGUARD_VACUITY_PROBE");
#else
    __ESBMC_assert(0, "VANGUARD_VACUITY_PROBE");
#endif
#endif
    return 0;
}
