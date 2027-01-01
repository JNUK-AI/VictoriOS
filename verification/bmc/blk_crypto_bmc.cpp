#include "victorios/fs/BlkCryptoVolume.hpp"

#include <assert.h>
#include <stdint.h>

extern "C" unsigned char __VERIFIER_nondet_uchar();

int main()
{
    victorios::fs::VolumeKeySlot slot;
    assert(!slot.active);

    uint8_t plain[victorios::fs::kBlkCryptoSectorBytes] {};
    uint8_t cipher[victorios::fs::kBlkCryptoSectorBytes] {};
    uint8_t tag[victorios::fs::kBlkMerkleTagBytes] {};
    assert(!victorios::fs::xtsEncryptSector(slot, 0ULL, plain, cipher));
    assert(!victorios::fs::xtsDecryptSector(slot, 0ULL, cipher, plain));
    assert(!victorios::fs::verifySectorMerkleTag(slot, 0ULL, cipher, tag));
    assert(!victorios::fs::xtsVerifyAndDecryptSector(slot, 0ULL, cipher, tag, plain));

    const uint8_t sym = __VERIFIER_nondet_uchar();
    uint8_t k1[32] { sym, 1U, 2U, 3U };
    uint8_t k2[32] { 4U, 5U, 6U, 7U };
    uint8_t mk[32] { 8U, 9U, 10U, 11U };
    uint8_t zeros[32] {};
    assert(!slot.load(nullptr, k2, mk));
    assert(!slot.load(zeros, k2, mk));
    assert(!slot.load(k1, k1, mk));
    assert(slot.load(k1, k2, mk));
    assert(slot.active);
    assert(slot.advanceGeneration(2ULL));
    assert(!slot.advanceGeneration(1ULL));

    uint8_t tweak[16] { 0x80U };
    victorios::fs::XtsOps::gfMulX(tweak);
    assert(tweak[0] == 0x00U);

    victorios::fs::zeroiseVolumeKey(slot);
    assert(!slot.active);
    assert(slot.dataKey[0] == 0U && slot.tweakKey[0] == 0U && slot.merkleKey[0] == 0U);

#ifdef VICTORIOS_BMC_VACUITY_PROBE
#if defined(CPROVER)
    __CPROVER_assert(0, "VANGUARD_VACUITY_PROBE");
#else
    __ESBMC_assert(0, "VANGUARD_VACUITY_PROBE");
#endif
#endif
    return 0;
}
