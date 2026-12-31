#pragma once

#include "victorios/crypto/Blake3SipHash.hpp"
#include "victorios/crypto/Curve25519.hpp"
#include "victorios/crypto/MlDsa65.hpp"
#include "victorios/types/Freestanding.hpp"

#include <stddef.h>
#include <stdint.h>

/// @brief Verified boot manifest validation, `PCR` bank extension, and `TPM 2.0` fallback policy.
namespace victorios::boot {

/// @brief Magic tag identifying a valid signed boot manifest (`"VCBTMNF1"`).
/// @satisfies VICTORIOS-BOOT-003-01
inline constexpr uint64_t kBootManifestMagic = 0x564342544D4E4631ULL;

/// @brief Format version for `BootManifest`.
/// @satisfies VICTORIOS-BOOT-003-01
inline constexpr uint32_t kBootManifestVersion = 1U;

/// @brief Number of tracked `PCR` slots in `PcrBankState`.
/// @satisfies VICTORIOS-BOOT-003-01
inline constexpr size_t kPcrBankCount = 16U;

/// @brief Outcome of evaluating hardware `TPM 2.0` availability against deployment posture.
/// @satisfies VICTORIOS-BOOT-003-01
enum class BootTpmDecision : uint8_t {
    /// @brief Hardware `TPM 2.0` is present; seal and extend `PCR` banks directly.
    UseHardwareTpm2 = 0U,
    /// @brief Hardware `TPM 2.0` is absent on non-critical posture; use software `Argon2id` fallback.
    SoftwareArgon2Fallback = 1U,
    /// @brief Hardware `TPM 2.0` is mandatory and absent; halt boot fail-closed.
    FailClosedHalt = 2U
};

/// @brief Signed boot manifest binding `kernel.elf` and `ramdisk.tar` digests to dual hybrid signatures.
/// @satisfies VICTORIOS-BOOT-003-01
struct BootManifest {
    /// @brief Magic signature (`kBootManifestMagic`).
    uint64_t magic { 0ULL };
    /// @brief Manifest schema version (`kBootManifestVersion`).
    uint32_t version { 0U };
    /// @brief Policy flags (bit `0` indicates hardened `critical_infrastructure` enforcement).
    uint32_t flags { 0U };
    /// @brief `BLAKE3` 32-byte digest of `kernel.elf`.
    uint8_t kernelDigest[victorios::crypto::kBlake3OutBytes] {};
    /// @brief `BLAKE3` 32-byte digest of `ramdisk.tar`.
    uint8_t ramdiskDigest[victorios::crypto::kBlake3OutBytes] {};
    /// @brief Classical `Ed25519` 64-byte signature over the 80-byte signed manifest header.
    uint8_t ed25519Sig[64] {};
    /// @brief Post-quantum `ML-DSA-65` signature over the 80-byte signed manifest header.
    victorios::crypto::MlDsa65Signature mlDsaSig {};

    /// @brief Check structural magic, version, and non-zero digest fields.
    /// @return True when header metadata and at least one digest byte are valid.
    constexpr bool isHeaderValid() const noexcept
    {
        if ((magic != kBootManifestMagic) || (version != kBootManifestVersion)) {
            return false;
        }
        uint8_t anyKernel = 0U;
        for (size_t i = 0U; i < victorios::crypto::kBlake3OutBytes; ++i) {
            anyKernel = static_cast<uint8_t>(
                static_cast<unsigned int>(anyKernel) | static_cast<unsigned int>(kernelDigest[i]));
        }
        return anyKernel != 0U;
    }
};

/// @brief Fixed-capacity bank of 32-byte `PCR` digest registers for deterministic boot measurement.
/// @satisfies VICTORIOS-BOOT-003-01
struct PcrBankState {
    /// @brief Current 32-byte `SHA`/`BLAKE3` digest value per `PCR` index.
    uint8_t values[kPcrBankCount][victorios::crypto::kBlake3OutBytes] {};
    /// @brief Monotonic count of extension operations performed on each `PCR` index.
    uint32_t extendCounts[kPcrBankCount] {};

    /// @brief Reset all `PCR` registers and extension counters to zero.
    constexpr void reset() noexcept
    {
        for (size_t i = 0U; i < kPcrBankCount; ++i) {
            extendCounts[i] = 0U;
            for (size_t b = 0U; b < victorios::crypto::kBlake3OutBytes; ++b) {
                values[i][b] = 0U;
            }
        }
    }
};

/// @brief Deterministic `PCR` extension computing `BLAKE3(old_pcr || measurement)`.
/// @param bank Mutable `PCR` bank state.
/// @param pcrIndex Target `PCR` index in `[0, kPcrBankCount)`.
/// @param measurement 32-byte artefact digest to fold into the `PCR`.
/// @return True when `pcrIndex` was valid and the `PCR` digest extended.
/// @satisfies VICTORIOS-BOOT-003-01
inline bool extendPcrDigest(
    PcrBankState& bank, size_t pcrIndex, const uint8_t measurement[victorios::crypto::kBlake3OutBytes]) noexcept
{
    if ((pcrIndex >= kPcrBankCount) || (measurement == nullptr)) {
        return false;
    }
    uint8_t combined[victorios::crypto::kBlake3OutBytes * 2U] {};
    for (size_t i = 0U; i < victorios::crypto::kBlake3OutBytes; ++i) {
        combined[i]                                      = bank.values[pcrIndex][i];
        combined[victorios::crypto::kBlake3OutBytes + i] = measurement[i];
    }
    victorios::crypto::blake3Hash(
        victorios::types::Span<const uint8_t>(combined, sizeof(combined)), bank.values[pcrIndex]);
    bank.extendCounts[pcrIndex] += 1U;
    return true;
}

/// @brief Verify both `Ed25519` and `ML-DSA-65` signatures over the canonical `BootManifest` header.
/// @param manifest Candidate boot manifest.
/// @param ed25519Pub 32-byte trusted `Ed25519` public key.
/// @param mlDsaPub Trusted `ML-DSA-65` public key.
/// @return True only when header fields and both classical and post-quantum signatures succeed.
/// @satisfies VICTORIOS-BOOT-003-01
inline bool verifyDualBootSignature(const BootManifest& manifest, const uint8_t ed25519Pub[32],
    const victorios::crypto::MlDsa65PublicKey& mlDsaPub) noexcept
{
    if ((ed25519Pub == nullptr) || !manifest.isHeaderValid()) {
        return false;
    }
    uint8_t signedHeader[80] {};
    for (size_t b = 0U; b < 8U; ++b) {
        signedHeader[b] = static_cast<uint8_t>((manifest.magic >> (b * 8U)) & 0xFFU);
    }
    for (size_t b = 0U; b < 4U; ++b) {
        signedHeader[8U + b]  = static_cast<uint8_t>((manifest.version >> (b * 8U)) & 0xFFU);
        signedHeader[12U + b] = static_cast<uint8_t>((manifest.flags >> (b * 8U)) & 0xFFU);
    }
    for (size_t i = 0U; i < victorios::crypto::kBlake3OutBytes; ++i) {
        signedHeader[16U + i] = manifest.kernelDigest[i];
        signedHeader[48U + i] = manifest.ramdiskDigest[i];
    }
    const victorios::types::Span<const uint8_t> msg(signedHeader, sizeof(signedHeader));
    const bool edOk = victorios::crypto::ed25519Verify(ed25519Pub, msg, manifest.ed25519Sig);
    const bool pqOk = victorios::crypto::mlDsa65Verify(mlDsaPub, msg, manifest.mlDsaSig);
    return edOk && pqOk;
}

/// @brief Decide whether to use `TPM 2.0`, fall back to `Argon2id`, or halt fail-closed.
/// @param tpm2Present True when firmware exposes a working `TPM 2.0` (`TCG2`) device.
/// @param requireTpm2 True under `critical_infrastructure` posture.
/// @param hasManifest True when a signed `BootManifest` is present on the boot volume.
/// @return Resolved `BootTpmDecision`.
/// @satisfies VICTORIOS-BOOT-003-01
constexpr BootTpmDecision evaluateBootFallbackPolicy(bool tpm2Present, bool requireTpm2, bool hasManifest) noexcept
{
    if (requireTpm2 && (!tpm2Present || !hasManifest)) {
        return BootTpmDecision::FailClosedHalt;
    }
    if (tpm2Present) {
        return BootTpmDecision::UseHardwareTpm2;
    }
    return BootTpmDecision::SoftwareArgon2Fallback;
}

} // namespace victorios::boot
