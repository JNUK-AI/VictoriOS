#include "victorios/boot/VerifiedBootPolicy.hpp"

#include <assert.h>
#include <stdint.h>

extern "C" unsigned char __VERIFIER_nondet_uchar();
extern "C" unsigned int __VERIFIER_nondet_uint();

int main()
{
    const bool tpm2Present     = (__VERIFIER_nondet_uchar() & 1U) != 0U;
    const bool requireTpm2     = (__VERIFIER_nondet_uchar() & 1U) != 0U;
    const bool hasManifest     = (__VERIFIER_nondet_uchar() & 1U) != 0U;
    const bool requireManifest = (__VERIFIER_nondet_uchar() & 1U) != 0U;

    const victorios::boot::BootTpmDecision dec
        = victorios::boot::evaluateBootFallbackPolicy(tpm2Present, requireTpm2, hasManifest, requireManifest);
    if (((requireTpm2 || requireManifest) && !hasManifest) || (requireTpm2 && !tpm2Present)) {
        assert(dec == victorios::boot::BootTpmDecision::FailClosedHalt);
    } else if (tpm2Present) {
        assert(dec == victorios::boot::BootTpmDecision::UseHardwareTpm2);
    } else {
        assert(dec == victorios::boot::BootTpmDecision::SoftwareArgon2Fallback);
    }

    victorios::boot::BootManifest manifest {};
    assert(!manifest.isHeaderValid());
    manifest.magic           = victorios::boot::kBootManifestMagic;
    manifest.version         = victorios::boot::kBootManifestVersion;
    manifest.kernelDigest[0] = 0xABU;
    assert(!manifest.isHeaderValid());
    manifest.ramdiskDigest[0] = 0xCDU;
    assert(manifest.isHeaderValid());

    victorios::boot::PcrBankState bank {};
    bank.reset();
    const uint8_t meas[32] { 0x11U, 0x22U };
    assert(!victorios::boot::extendPcrDigest(bank, victorios::boot::kPcrBankCount, meas));
    assert(victorios::boot::extendPcrDigest(bank, 8U, meas));
    assert(bank.extendCounts[8] == 1U);

#ifdef VICTORIOS_BMC_VACUITY_PROBE
#if defined(CPROVER)
    __CPROVER_assert(0, "VANGUARD_VACUITY_PROBE");
#else
    __ESBMC_assert(0, "VANGUARD_VACUITY_PROBE");
#endif
#endif
    return 0;
}
