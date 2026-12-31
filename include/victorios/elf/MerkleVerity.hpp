#pragma once

#include "victorios/crypto/Blake3SipHash.hpp"
#include "victorios/crypto/Curve25519.hpp"
#include "victorios/crypto/MlDsa65.hpp"
#include "victorios/types/Freestanding.hpp"

#include <stddef.h>
#include <stdint.h>

/// @brief Executable hybrid signature checks, `BLAKE3` Merkle page proofs, and `noexec` mount policy.
namespace victorios::elf {

/// @brief Magic tag identifying a valid executable verity header (`"VCVRTY01"`).
/// @satisfies VICTORIOS-ELF-003-01
inline constexpr uint64_t kVerityHeaderMagic = 0x5643565254593031ULL;

/// @brief Format version for `VerityHeader`.
/// @satisfies VICTORIOS-ELF-003-01
inline constexpr uint32_t kVerityHeaderVersion = 1U;

/// @brief Maximum supported Merkle tree depth (`65,536` pages = `256 MB` executable cap).
/// @satisfies VICTORIOS-ELF-003-01
inline constexpr size_t kMaxMerkleDepth = 16U;

/// @brief Signed executable verity metadata binding a `BLAKE3` Merkle root to dual signatures.
/// @satisfies VICTORIOS-ELF-003-01
struct VerityHeader {
    /// @brief Magic signature (`kVerityHeaderMagic`).
    uint64_t magic { 0ULL };
    /// @brief Schema version (`kVerityHeaderVersion`).
    uint32_t version { 0U };
    /// @brief Total protected 4 kB page count (`>= 1` and `<= (1 << kMaxMerkleDepth)`).
    uint32_t pageCount { 0U };
    /// @brief `BLAKE3` 32-byte Merkle tree root digest.
    uint8_t rootDigest[victorios::crypto::kBlake3OutBytes] {};
    /// @brief Classical `Ed25519` 64-byte signature over the 48-byte canonical header.
    uint8_t ed25519Sig[64] {};
    /// @brief Post-quantum `ML-DSA-65` signature over the 48-byte canonical header.
    victorios::crypto::MlDsa65Signature mlDsaSig {};

    /// @brief Check structural magic, version, and bounded page count.
    /// @return True when header metadata satisfies bounds.
    constexpr bool isValidBounds() const noexcept
    {
        return (magic == kVerityHeaderMagic) && (version == kVerityHeaderVersion) && (pageCount > 0U)
            && (pageCount <= (1U << kMaxMerkleDepth));
    }
};

/// @brief Inclusion proof linking one 4 kB page digest to a `VerityHeader` Merkle root.
/// @satisfies VICTORIOS-ELF-003-01
struct MerkleProof {
    /// @brief Zero-based page index inside the protected executable.
    uint32_t pageIndex { 0U };
    /// @brief Number of valid sibling hash levels in `[0, kMaxMerkleDepth]`.
    uint32_t depth { 0U };
    /// @brief Sibling 32-byte `BLAKE3` node digests from leaf level upward.
    uint8_t siblings[kMaxMerkleDepth][victorios::crypto::kBlake3OutBytes] {};

    /// @brief Validate bounded depth and leaf index bounds.
    /// @param totalPages Total page count advertised by `VerityHeader`.
    /// @return True when `depth` and `pageIndex` fit within the bounded tree.
    constexpr bool isValidFor(uint32_t totalPages) const noexcept
    {
        if ((depth > kMaxMerkleDepth) || (totalPages == 0U) || (pageIndex >= totalPages)) {
            return false;
        }
        return (pageIndex >> depth) == 0U;
    }

    /// @brief Reset proof fields and zeroise stored sibling hashes.
    constexpr void clear() noexcept
    {
        pageIndex = 0U;
        depth     = 0U;
        for (size_t lvl = 0U; lvl < kMaxMerkleDepth; ++lvl) {
            for (size_t b = 0U; b < victorios::crypto::kBlake3OutBytes; ++b) {
                siblings[lvl][b] = 0U;
            }
        }
    }
};

/// @brief Compute a canonical 32-byte `BLAKE3` digest of a single memory page or data block.
/// @param pageBytes Input page byte span.
/// @param outDigest Output 32-byte digest buffer.
/// @satisfies VICTORIOS-ELF-003-01
inline void computeMerkleLeafDigest(
    victorios::types::Span<const uint8_t> pageBytes, uint8_t outDigest[victorios::crypto::kBlake3OutBytes]) noexcept
{
    victorios::crypto::blake3Hash(pageBytes, outDigest);
}

/// @brief Verify both `Ed25519` and `ML-DSA-65` signatures over a `VerityHeader`.
/// @param hdr Candidate executable verity header.
/// @param ed25519Pub 32-byte trusted `Ed25519` public key.
/// @param mlDsaPub Trusted `ML-DSA-65` public key.
/// @return True only when header bounds and both hybrid signatures verify.
/// @satisfies VICTORIOS-ELF-003-01
inline bool verifyExecSignature(
    const VerityHeader& hdr, const uint8_t ed25519Pub[32], const victorios::crypto::MlDsa65PublicKey& mlDsaPub) noexcept
{
    if ((ed25519Pub == nullptr) || !hdr.isValidBounds()) {
        return false;
    }
    uint8_t payload[48] {};
    for (size_t b = 0U; b < 8U; ++b) {
        payload[b] = static_cast<uint8_t>((hdr.magic >> (b * 8U)) & 0xFFU);
    }
    for (size_t b = 0U; b < 4U; ++b) {
        payload[8U + b]  = static_cast<uint8_t>((hdr.version >> (b * 8U)) & 0xFFU);
        payload[12U + b] = static_cast<uint8_t>((hdr.pageCount >> (b * 8U)) & 0xFFU);
    }
    for (size_t i = 0U; i < victorios::crypto::kBlake3OutBytes; ++i) {
        payload[16U + i] = hdr.rootDigest[i];
    }
    const victorios::types::Span<const uint8_t> msg(payload, sizeof(payload));
    const bool edOk = victorios::crypto::ed25519Verify(ed25519Pub, msg, hdr.ed25519Sig);
    const bool pqOk = victorios::crypto::mlDsa65Verify(mlDsaPub, msg, hdr.mlDsaSig);
    return edOk && pqOk;
}

/// @brief Walk a `BLAKE3` Merkle inclusion proof from `pageBytes` to `hdr.rootDigest`.
/// @param hdr Validated verity header holding `rootDigest` and `pageCount`.
/// @param pageBytes Raw bytes of the page at `proof.pageIndex`.
/// @param proof Bounded inclusion proof from leaf to root.
/// @return True when the folded digest matches `hdr.rootDigest` in constant time.
/// @satisfies VICTORIOS-ELF-003-01
inline bool verifyMerklePage(
    const VerityHeader& hdr, victorios::types::Span<const uint8_t> pageBytes, const MerkleProof& proof) noexcept
{
    if (!hdr.isValidBounds() || !proof.isValidFor(hdr.pageCount)) {
        return false;
    }
    uint8_t acc[victorios::crypto::kBlake3OutBytes] {};
    computeMerkleLeafDigest(pageBytes, acc);
    uint32_t idx = proof.pageIndex;
    uint8_t pair[victorios::crypto::kBlake3OutBytes * 2U] {};
    for (uint32_t lvl = 0U; lvl < proof.depth; ++lvl) {
        const bool isRight = (idx & 1U) != 0U;
        for (size_t b = 0U; b < victorios::crypto::kBlake3OutBytes; ++b) {
            pair[b]                                      = isRight ? proof.siblings[lvl][b] : acc[b];
            pair[victorios::crypto::kBlake3OutBytes + b] = isRight ? acc[b] : proof.siblings[lvl][b];
        }
        victorios::crypto::blake3Hash(victorios::types::Span<const uint8_t>(pair, sizeof(pair)), acc);
        idx >>= 1U;
    }
    return victorios::crypto::ctEqual(acc, hdr.rootDigest, victorios::crypto::kBlake3OutBytes);
}

/// @brief Enforce non-executable policy on writable mounts and shared memory mappings.
/// @param requireSignedExec True when hardened execution enforcement is active.
/// @param isWritableMount True when the backing mount or mapping allows writes.
/// @param isNoExecMount True when the mount carries an explicit `noexec` flag.
/// @param isSharedMemory True when the mapping originates from writable shared memory.
/// @return True when execution or `PROT_EXEC` mapping is permitted.
/// @satisfies VICTORIOS-ELF-003-01
constexpr bool checkNoExecMountPolicy(
    bool requireSignedExec, bool isWritableMount, bool isNoExecMount, bool isSharedMemory) noexcept
{
    if (!requireSignedExec) {
        return !isNoExecMount;
    }
    return !isNoExecMount && !isWritableMount && !isSharedMemory;
}

} // namespace victorios::elf
