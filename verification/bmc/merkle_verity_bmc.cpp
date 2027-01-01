#include "victorios/elf/MerkleVerity.hpp"

#include <assert.h>
#include <stdint.h>

extern "C" unsigned char __VERIFIER_nondet_uchar();
extern "C" unsigned int __VERIFIER_nondet_uint();

int main()
{
    const bool reqSigned = (__VERIFIER_nondet_uchar() & 1U) != 0U;
    const bool writable  = (__VERIFIER_nondet_uchar() & 1U) != 0U;
    const bool noexec    = (__VERIFIER_nondet_uchar() & 1U) != 0U;
    const bool shmem     = (__VERIFIER_nondet_uchar() & 1U) != 0U;

    const bool ok = victorios::elf::checkNoExecMountPolicy(reqSigned, writable, noexec, shmem);
    if (noexec) {
        assert(!ok);
    }
    if (reqSigned && (writable || shmem)) {
        assert(!ok);
    }

    victorios::elf::VerityHeader hdr {};
    assert(!hdr.isValidBounds());
    hdr.magic         = victorios::elf::kVerityHeaderMagic;
    hdr.version       = victorios::elf::kVerityHeaderVersion;
    hdr.pageCount     = 1U;
    hdr.fileSizeBytes = 4ULL;
    assert(hdr.isValidBounds());

    victorios::elf::MerkleProof proof {};
    proof.depth     = static_cast<uint32_t>(__VERIFIER_nondet_uint() % 20U);
    proof.pageIndex = static_cast<uint32_t>(__VERIFIER_nondet_uint() % 8U);
    if ((proof.depth != victorios::elf::MerkleProof::requiredDepthFor(hdr.pageCount))
        || (proof.pageIndex >= hdr.pageCount)) {
        assert(!proof.isValidFor(hdr.pageCount));
    }
    proof.clear();
    assert(proof.depth == 0U && proof.pageIndex == 0U);

    const uint8_t page[4] { 1U, 2U, 3U, 4U };
    uint8_t digest[32] {};
    victorios::elf::computeMerkleLeafDigest(0U, page, digest);
    proof.pageIndex = 0U;
    proof.depth     = 0U;
    for (size_t i = 0U; i < 32U; ++i) {
        hdr.rootDigest[i] = digest[i];
    }
    assert(victorios::elf::verifyMerklePage(hdr, page, proof));

#ifdef VICTORIOS_BMC_VACUITY_PROBE
#if defined(CPROVER)
    __CPROVER_assert(0, "VANGUARD_VACUITY_PROBE");
#else
    __ESBMC_assert(0, "VANGUARD_VACUITY_PROBE");
#endif
#endif
    return 0;
}
