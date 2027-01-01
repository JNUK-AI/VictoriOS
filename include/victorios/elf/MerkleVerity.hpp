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

/// @brief Standard protected executable page size in bytes (`4 kB`).
/// @satisfies VICTORIOS-ELF-003-01
inline constexpr size_t kVerityPageBytes = 4096U;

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
    /// @brief Exact protected image byte size covering all `pageCount` pages.
    uint64_t fileSizeBytes { 0ULL };
    /// @brief `BLAKE3` 32-byte Merkle tree root digest.
    uint8_t rootDigest[victorios::crypto::kBlake3OutBytes] {};
    /// @brief Classical `Ed25519` 64-byte signature over the 56-byte canonical header.
    uint8_t ed25519Sig[64] {};
    /// @brief Post-quantum `ML-DSA-65` signature over the 56-byte canonical header.
    victorios::crypto::MlDsa65Signature mlDsaSig {};

    /// @brief Check structural magic, version, bounded page count, and exact file-size span.
    /// @return True when header metadata satisfies bounds.
    constexpr bool isValidBounds() const noexcept
    {
        if ((magic != kVerityHeaderMagic) || (version != kVerityHeaderVersion) || (pageCount == 0U)
            || (pageCount > (1U << kMaxMerkleDepth))) {
            return false;
        }
        const uint64_t minBytes = static_cast<uint64_t>(pageCount - 1U) * kVerityPageBytes;
        const uint64_t maxBytes = static_cast<uint64_t>(pageCount) * kVerityPageBytes;
        return (fileSizeBytes > minBytes) && (fileSizeBytes <= maxBytes);
    }

    /// @brief Return exact expected byte length for `pageIdx` under `fileSizeBytes`.
    /// @param pageIdx Zero-based page index (`< pageCount`).
    /// @return `4096` for full pages, exact tail length for the last page, or `0` when invalid.
    constexpr size_t expectedPageSize(uint32_t pageIdx) const noexcept
    {
        if (!isValidBounds() || (pageIdx >= pageCount)) {
            return 0U;
        }
        if ((pageIdx + 1U) < pageCount) {
            return kVerityPageBytes;
        }
        return static_cast<size_t>(fileSizeBytes - (static_cast<uint64_t>(pageIdx) * kVerityPageBytes));
    }

    /// @brief Serialise the 56-byte canonical header payload covered by hybrid signatures.
    /// @param out56 Output buffer (`magic:8 || version:4 || pageCount:4 || fileSizeBytes:8 || rootDigest:32`).
    void serializeSignedPayload(uint8_t out56[56]) const noexcept
    {
        for (size_t b = 0U; b < 8U; ++b) {
            out56[b]       = static_cast<uint8_t>((magic >> (b * 8U)) & 0xFFULL);
            out56[16U + b] = static_cast<uint8_t>((fileSizeBytes >> (b * 8U)) & 0xFFULL);
        }
        for (size_t b = 0U; b < 4U; ++b) {
            out56[8U + b]  = static_cast<uint8_t>((version >> (b * 8U)) & 0xFFU);
            out56[12U + b] = static_cast<uint8_t>((pageCount >> (b * 8U)) & 0xFFU);
        }
        for (size_t i = 0U; i < victorios::crypto::kBlake3OutBytes; ++i) {
            out56[24U + i] = rootDigest[i];
        }
    }
};

/// @brief Inclusion proof linking one 4 kB page digest to a `VerityHeader` Merkle root.
/// @satisfies VICTORIOS-ELF-003-01
struct MerkleProof {
    /// @brief Zero-based page index inside the protected executable.
    uint32_t pageIndex { 0U };
    /// @brief Number of valid sibling hash levels matching `ceilLog2(pageCount)`.
    uint32_t depth { 0U };
    /// @brief Sibling 32-byte `BLAKE3` node digests from leaf level upward.
    uint8_t siblings[kMaxMerkleDepth][victorios::crypto::kBlake3OutBytes] {};

    /// @brief Compute exact canonical binary Merkle tree depth `ceil(log2(totalPages))`.
    /// @param totalPages Protected page count.
    /// @return Exact required proof depth in `[0, kMaxMerkleDepth]`, or `kMaxMerkleDepth + 1` when invalid.
    static constexpr uint32_t requiredDepthFor(uint32_t totalPages) noexcept
    {
        if ((totalPages == 0U) || (totalPages > (1U << kMaxMerkleDepth))) {
            return static_cast<uint32_t>(kMaxMerkleDepth + 1U);
        }
        uint32_t depth = 0U;
        uint32_t cap   = 1U;
        while (cap < totalPages) {
            cap <<= 1U;
            ++depth;
        }
        return depth;
    }

    /// @brief Compute domain-separated internal node hash `BLAKE3(0x01 || left || right)`.
    /// @param left Left 32-byte child digest.
    /// @param right Right 32-byte child digest.
    /// @param outDigest Output 32-byte parent digest.
    static void hashInternalNode(const uint8_t left[victorios::crypto::kBlake3OutBytes],
        const uint8_t right[victorios::crypto::kBlake3OutBytes],
        uint8_t outDigest[victorios::crypto::kBlake3OutBytes]) noexcept
    {
        uint8_t buf[1U + (victorios::crypto::kBlake3OutBytes * 2U)] {};
        buf[0] = 0x01U;
        for (size_t b = 0U; b < victorios::crypto::kBlake3OutBytes; ++b) {
            buf[1U + b]                                      = left[b];
            buf[1U + victorios::crypto::kBlake3OutBytes + b] = right[b];
        }
        victorios::crypto::blake3Hash(victorios::types::Span<const uint8_t>(buf, sizeof(buf)), outDigest);
    }

    /// @brief Validate exact tree depth and leaf index bounds.
    /// @param totalPages Total page count advertised by `VerityHeader`.
    /// @return True when `depth == ceilLog2(totalPages)` and `pageIndex < totalPages`.
    constexpr bool isValidFor(uint32_t totalPages) const noexcept
    {
        const uint32_t expected = requiredDepthFor(totalPages);
        if ((expected > kMaxMerkleDepth) || (depth != expected) || (pageIndex >= totalPages)) {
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

/// @brief Compute a domain-separated leaf digest `BLAKE3(0x00 || LE32(pageIndex) || pageBytes)`.
/// @param pageIndex Zero-based page index bound into the leaf hash.
/// @param pageBytes Input page byte span.
/// @param outDigest Output 32-byte digest buffer.
/// @satisfies VICTORIOS-ELF-003-01
inline void computeMerkleLeafDigest(uint32_t pageIndex, victorios::types::Span<const uint8_t> pageBytes,
    uint8_t outDigest[victorios::crypto::kBlake3OutBytes]) noexcept
{
    uint8_t prefix[5] {
        0x00U,
        static_cast<uint8_t>(pageIndex & 0xFFU),
        static_cast<uint8_t>((pageIndex >> 8U) & 0xFFU),
        static_cast<uint8_t>((pageIndex >> 16U) & 0xFFU),
        static_cast<uint8_t>((pageIndex >> 24U) & 0xFFU),
    };
    victorios::crypto::Blake3Hasher hasher;
    hasher.init();
    hasher.update(victorios::types::Span<const uint8_t>(prefix, sizeof(prefix)));
    hasher.update(pageBytes);
    hasher.finalize(outDigest);
    hasher.clear();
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
    uint8_t payload[56] {};
    hdr.serializeSignedPayload(payload);
    const victorios::types::Span<const uint8_t> msg(payload, sizeof(payload));
    const bool edOk = victorios::crypto::ed25519Verify(ed25519Pub, msg, hdr.ed25519Sig);
    const bool pqOk = victorios::crypto::mlDsa65Verify(mlDsaPub, msg, hdr.mlDsaSig);
    return edOk && pqOk;
}

/// @brief Walk a domain-separated `BLAKE3` Merkle inclusion proof from `pageBytes` to `hdr.rootDigest`.
/// @param hdr Validated verity header holding `rootDigest`, `pageCount`, and `fileSizeBytes`.
/// @param pageBytes Raw bytes of the page matching `hdr.expectedPageSize(proof.pageIndex)`.
/// @param proof Exact-depth inclusion proof from leaf to root.
/// @return True when the folded digest matches `hdr.rootDigest` in constant time.
/// @satisfies VICTORIOS-ELF-003-01
inline bool verifyMerklePage(
    const VerityHeader& hdr, victorios::types::Span<const uint8_t> pageBytes, const MerkleProof& proof) noexcept
{
    if (!hdr.isValidBounds() || !proof.isValidFor(hdr.pageCount)) {
        return false;
    }
    const size_t expectedLen = hdr.expectedPageSize(proof.pageIndex);
    if ((expectedLen == 0U) || (pageBytes.data() == nullptr) || (pageBytes.size() != expectedLen)) {
        return false;
    }
    uint8_t acc[victorios::crypto::kBlake3OutBytes] {};
    computeMerkleLeafDigest(proof.pageIndex, pageBytes, acc);
    uint32_t idx = proof.pageIndex;
    for (uint32_t lvl = 0U; lvl < proof.depth; ++lvl) {
        const bool isRight = (idx & 1U) != 0U;
        if (isRight) {
            MerkleProof::hashInternalNode(proof.siblings[lvl], acc, acc);
        } else {
            MerkleProof::hashInternalNode(acc, proof.siblings[lvl], acc);
        }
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
