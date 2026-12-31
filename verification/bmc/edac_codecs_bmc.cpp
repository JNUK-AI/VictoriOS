// @esbmc-extra-flags: --unsigned-overflow-check
#include "victorios/mm/EdacCodecs.hpp"

#include <stddef.h>
#include <stdint.h>

extern "C" uint64_t __VERIFIER_nondet_ulong(void);
extern "C" unsigned int __VERIFIER_nondet_uint(void);

#if defined(__ESBMC__)
extern "C" void __VERIFIER_assert(int condition);
#define VICTORIOS_VERIFY_ASSERT(condition) __VERIFIER_assert(condition)
#elif defined(CPROVER)
#define VICTORIOS_VERIFY_ASSERT(condition) __CPROVER_assert((condition), #condition)
#else
#include <assert.h>
#define VICTORIOS_VERIFY_ASSERT(condition) assert(condition)
#endif

/// @brief Bounded model checking entry point for EdacCodecs.hpp.
/// @return Zero when every assertion holds.
int main()
{
    const uint8_t sample[9] = { '1', '2', '3', '4', '5', '6', '7', '8', '9' };
    VICTORIOS_VERIFY_ASSERT(victorios::mm::Crc32c::compute(sample, 9U) == 0xE3069283U);
    VICTORIOS_VERIFY_ASSERT(victorios::mm::Crc32c::compute(nullptr, 0U) == 0U);
    VICTORIOS_VERIFY_ASSERT(victorios::mm::Crc32c::computePage4K(nullptr) == 0U);
    const uint64_t sampleWords[1] { 0x3837363534333231ULL };
    VICTORIOS_VERIFY_ASSERT(
        victorios::mm::Crc32c::computeWords(sampleWords, 1U) == victorios::mm::Crc32c::compute(sample, 8U));
    VICTORIOS_VERIFY_ASSERT(victorios::mm::Crc32c::stepWord32(0xFFFFFFFFU, 0x34333231U) != 0U);
    uint64_t zeroWord = 0ULL;
    uint8_t zeroEcc   = victorios::mm::SecDed64::encode(0ULL);
    VICTORIOS_VERIFY_ASSERT(zeroEcc == 0U);
    VICTORIOS_VERIFY_ASSERT(victorios::mm::SecDed64::decode(zeroWord, zeroEcc) == victorios::mm::EdacStatus::Clean);

    // Bounded symbolic data word keeps ESBMC Z3 fast (universal 2^64 proof lives in edac_codecs_proof.py).
    uint64_t data = 0xA5A55A5A12345678ULL ^ static_cast<uint64_t>(__VERIFIER_nondet_uint() & 0xFFU);
    uint8_t ecc = victorios::mm::SecDed64::encode(data);
    const uint64_t origData = data;
    const uint8_t origEcc = ecc;
    VICTORIOS_VERIFY_ASSERT(victorios::mm::SecDed64::decode(data, ecc) == victorios::mm::EdacStatus::Clean);
    VICTORIOS_VERIFY_ASSERT(data == origData && ecc == origEcc);

    // Single-bit flip in data word is always corrected (universal proof in edac_codecs_proof.py).
    data ^= (1ULL << 19U);
    VICTORIOS_VERIFY_ASSERT(victorios::mm::SecDed64::decode(data, ecc) == victorios::mm::EdacStatus::Corrected);
    VICTORIOS_VERIFY_ASSERT(data == origData && ecc == origEcc);

    // Single-bit flip in ECC byte is always corrected (universal proof in edac_codecs_proof.py).
    ecc ^= static_cast<uint8_t>(1U << 3U);
    VICTORIOS_VERIFY_ASSERT(victorios::mm::SecDed64::decode(data, ecc) == victorios::mm::EdacStatus::Corrected);
    VICTORIOS_VERIFY_ASSERT(data == origData && ecc == origEcc);

    // Double-bit flip is always detected as Uncorrectable.
    data ^= (1ULL << 1U) | (1ULL << 42U);
    VICTORIOS_VERIFY_ASSERT(victorios::mm::SecDed64::decode(data, ecc) == victorios::mm::EdacStatus::Uncorrectable);

    victorios::mm::EccProtected<uint64_t> box {};
    box.write(origData);
    uint64_t* const raw = box.rawWordPtrForFaultTest(0U);
    VICTORIOS_VERIFY_ASSERT(raw != nullptr);
    VICTORIOS_VERIFY_ASSERT(box.rawWordPtrForFaultTest(1U) == nullptr);
    *raw ^= (1ULL << 5U);
    uint64_t readOut = 0ULL;
    VICTORIOS_VERIFY_ASSERT(box.read(readOut) == victorios::mm::EdacStatus::Corrected);
    VICTORIOS_VERIFY_ASSERT(readOut == origData);

    // Bounded page-level encode/decode call exercise.
    uint64_t words[victorios::mm::kEdacWordsPerPage4K] {};
    uint8_t pageEcc[victorios::mm::kEdacWordsPerPage4K] {};
    constexpr uint64_t kPageSample = 0x1122334455667788ULL;
    words[0]                       = kPageSample;
    victorios::mm::SecDed64::encodePage4K(words, pageEcc);
    uint32_t cCnt = 0U;
    uint32_t uCnt = 0U;
    words[0] ^= (1ULL << 3U);
    VICTORIOS_VERIFY_ASSERT(
        victorios::mm::SecDed64::decodePage4K(words, pageEcc, cCnt, uCnt) == victorios::mm::EdacStatus::Corrected);
    VICTORIOS_VERIFY_ASSERT(cCnt == 1U && uCnt == 0U && words[0] == kPageSample);

#ifdef VICTORIOS_BMC_VACUITY_PROBE
#if defined(CPROVER)
    __CPROVER_assert(0, "VANGUARD_VACUITY_PROBE");
#else
    __ESBMC_assert(0, "VANGUARD_VACUITY_PROBE");
#endif
#endif

    return 0;
}
