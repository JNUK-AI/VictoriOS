#include "victorios/crypto/Aes256Gcm.hpp"
#include "victorios/crypto/Blake3SipHash.hpp"
#include "victorios/crypto/ChaChaPoly1305.hpp"
#include "victorios/crypto/Curve25519.hpp"
#include "victorios/crypto/KdfHmacArgon2.hpp"
#include "victorios/crypto/MlDsa65.hpp"
#include "victorios/crypto/MlKem768.hpp"
#include "victorios/crypto/P256RsaVerify.hpp"

#include <assert.h>
#include <stddef.h>
#include <stdint.h>

extern "C" int LLVMFuzzerTestOneInput(const uint8_t* data, size_t size)
{
    if ((data == nullptr) || (size < 2U))
        return 0;
    const uint8_t mode     = static_cast<uint8_t>(data[0] % 6U);
    const uint8_t* payload = data + 1U;
    const size_t len       = size - 1U;
    const victorios::types::Span<const uint8_t> span(payload, len);

    uint8_t key[32] {};
    uint8_t nonce12[12] {};
    uint8_t nonce24[24] {};
    for (size_t i = 0U; i < 32U; ++i)
        key[i] = (i < len) ? payload[i] : static_cast<uint8_t>(i);
    for (size_t i = 0U; i < 12U; ++i)
        nonce12[i] = (i < len) ? payload[i] : 0U;
    for (size_t i = 0U; i < 24U; ++i)
        nonce24[i] = (i < len) ? payload[i] : 0U;

    switch (mode) {
    case 0U: {
        const size_t ptLen = len < 64U ? len : 64U;
        const victorios::types::Span<const uint8_t> pt(payload, ptLen);
        uint8_t ct[80] {};
        uint8_t out[64] {};
        assert(victorios::crypto::aeadSeal(key, nonce12, {}, pt, victorios::types::Span<uint8_t>(ct, ptLen + 16U)));
        assert(victorios::crypto::aeadOpen(key, nonce12, {}, victorios::types::Span<const uint8_t>(ct, ptLen + 16U),
            victorios::types::Span<uint8_t>(out, ptLen)));
        assert(victorios::crypto::ctEqual(pt.data(), out, ptLen));
        assert(victorios::crypto::xAeadSeal(key, nonce24, {}, pt, victorios::types::Span<uint8_t>(ct, ptLen + 16U)));
        assert(victorios::crypto::xAeadOpen(key, nonce24, {}, victorios::types::Span<const uint8_t>(ct, ptLen + 16U),
            victorios::types::Span<uint8_t>(out, ptLen)));
        break;
    }
    case 1U: {
        const size_t ptLen = len < 48U ? len : 48U;
        const victorios::types::Span<const uint8_t> pt(payload, ptLen);
        uint8_t ct[64] {};
        uint8_t out[48] {};
        assert(victorios::crypto::aesGcmSeal(key, nonce12, {}, pt, victorios::types::Span<uint8_t>(ct, ptLen + 16U)));
        assert(victorios::crypto::aesGcmOpen(key, nonce12, {}, victorios::types::Span<const uint8_t>(ct, ptLen + 16U),
            victorios::types::Span<uint8_t>(out, ptLen)));
        assert(victorios::crypto::ctEqual(pt.data(), out, ptLen));
        break;
    }
    case 2U: {
        uint8_t d1[32] {};
        uint8_t d2[32] {};
        victorios::crypto::blake3Hash(span, d1);
        victorios::crypto::blake3Hash(span, d2);
        assert(victorios::crypto::ctEqual(d1, d2, 32U));
        const uint64_t t1 = victorios::crypto::sipHash24(key, span);
        const uint64_t t2 = victorios::crypto::sipHash24(key, span);
        assert(t1 == t2);
        break;
    }
    case 3U: {
        uint8_t prk[32] {};
        uint8_t okm[32] {};
        victorios::crypto::hkdfExtract(span, key, prk);
        assert(victorios::crypto::hkdfExpand(prk, span, okm));
        break;
    }
    case 4U: {
        victorios::crypto::P256PublicKey p256;
        if (victorios::crypto::parseCanonicalP256Key(span, p256))
            (void)victorios::crypto::ecdsaP256Verify(p256, span, span);
        uint8_t sig[64] {};
        (void)victorios::crypto::ed25519Verify(key, span, sig);
        break;
    }
    default: {
        victorios::crypto::MlKem768PublicKey ek;
        for (size_t i = 0U; i < 1184U && i < len; ++i)
            ek.bytes[i] = payload[i];
        uint8_t ct[1088] {};
        uint8_t ss[32] {};
        (void)victorios::crypto::mlKem768Encaps(ek, key, ct, ss);
        break;
    }
    }
    return 0;
}
