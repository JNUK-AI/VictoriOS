#pragma once

#include "victorios/crypto/ChaChaPoly1305.hpp"
#include "victorios/types/Freestanding.hpp"

#include <stddef.h>
#include <stdint.h>

namespace victorios::crypto {

/// @brief Byte size of a default `BLAKE3` digest output.
inline constexpr size_t kBlake3OutBytes = 32U;
/// @brief Byte size of a `BLAKE3` keyed hash key.
inline constexpr size_t kBlake3KeyBytes = 32U;
/// @brief Byte size of a `SipHash`-2-4 key.
inline constexpr size_t kSipHashKeyBytes = 16U;

/// @brief Streaming `BLAKE3` cryptographic hash state supporting arbitrary chunk trees.
/// @satisfies VICTORIOS-CRYPTO-001-03
class Blake3Hasher {
public:
    /// @brief Construct an initialised standard unkeyed `BLAKE3` hasher.
    constexpr Blake3Hasher() noexcept = default;

    /// @brief Zero internal key and chaining value state on destruction.
    ~Blake3Hasher() noexcept
    {
        if (dirty_) {
            clear();
        }
    }

    /// @brief Deleted copy constructor preventing duplication of keyed state.
    Blake3Hasher(const Blake3Hasher&) = delete;
    /// @brief Deleted copy assignment preventing duplication of keyed state.
    Blake3Hasher& operator=(const Blake3Hasher&) = delete;
    /// @brief Deleted move constructor preventing accidental transfer of keyed state.
    Blake3Hasher(Blake3Hasher&&) = delete;
    /// @brief Deleted move assignment preventing accidental transfer of keyed state.
    Blake3Hasher& operator=(Blake3Hasher&&) = delete;

    /// @brief Reset the hasher for standard unkeyed `BLAKE3` hashing.
    void init() noexcept
    {
        dirty_ = true;
        for (size_t i = 0U; i < 8U; ++i)
            keyWords_[i] = kIv[i];
        flags_ = 0U;
        resetChunk(0ULL);
        stackLen_ = 0U;
    }

    /// @brief Reset the hasher for keyed `BLAKE3` `MAC` mode.
    /// @param key 32-byte secret key.
    void initKeyed(const uint8_t key[kBlake3KeyBytes]) noexcept
    {
        dirty_ = true;
        for (size_t i = 0U; i < 8U; ++i)
            keyWords_[i] = ChaCha20Block::loadLe32(key + (i * 4U));
        flags_ = kFlagKeyedHash;
        resetChunk(0ULL);
        stackLen_ = 0U;
    }

    /// @brief Absorb arbitrary input bytes into the `BLAKE3` Merkle tree.
    /// @param input Input byte span.
    void update(victorios::types::Span<const uint8_t> input) noexcept
    {
        dirty_        = true;
        size_t offset = 0U;
        while (offset < input.size()) {
            if (chunkBytes() == kChunkLen) {
                uint32_t cv[8] {};
                compressChunkOutput(cv, false);
                addChunkChainingValue(cv, chunkCounter_ + 1ULL);
                resetChunk(chunkCounter_ + 1ULL);
            }
            const size_t want = kBlockLen - blockLen_;
            const size_t rem  = input.size() - offset;
            const size_t take = rem < want ? rem : want;
            for (size_t i = 0U; i < take; ++i)
                block_[blockLen_ + i] = input[offset + i];
            blockLen_ += take;
            offset += take;
            if ((blockLen_ == kBlockLen) && (chunkBytes() < kChunkLen)) {
                const uint64_t meta[3] { chunkCounter_, static_cast<uint64_t>(kBlockLen),
                    static_cast<uint64_t>(flags_ | ((blocksCompressed_ == 0U) ? kFlagChunkStart : 0U)) };
                compress(cv_, block_, meta, cv_);
                ++blocksCompressed_;
                blockLen_ = 0U;
                ChaCha20Block::wipeSecret(block_, sizeof(block_));
            }
        }
    }

    /// @brief Finalise and write the 32-byte `BLAKE3` root digest.
    /// @param out Output buffer receiving 32 digest bytes.
    void finalize(uint8_t out[kBlake3OutBytes]) noexcept
    {
        uint32_t parentCv[8] {};
        uint8_t rootBlock[kBlockLen] {};
        uint32_t rootFlags = flags_ | kFlagChunkEnd;
        if (blocksCompressed_ == 0U)
            rootFlags |= kFlagChunkStart;
        uint32_t inputCv[8] {};
        for (size_t i = 0U; i < 8U; ++i)
            inputCv[i] = cv_[i];
        uint32_t blockLen = static_cast<uint32_t>(blockLen_);
        uint64_t counter  = chunkCounter_;
        for (size_t i = 0U; i < kBlockLen; ++i)
            rootBlock[i] = (i < blockLen_) ? block_[i] : static_cast<uint8_t>(0U);
        size_t remaining = stackLen_;
        while (remaining > 0U) {
            const uint64_t meta[3] { counter, static_cast<uint64_t>(blockLen), static_cast<uint64_t>(rootFlags) };
            compress(inputCv, rootBlock, meta, parentCv);
            --remaining;
            for (size_t i = 0U; i < 8U; ++i)
                ChaCha20Block::storeLe32(rootBlock + (i * 4U), cvStack_[remaining][i]);
            for (size_t i = 0U; i < 8U; ++i)
                ChaCha20Block::storeLe32(rootBlock + 32U + (i * 4U), parentCv[i]);
            for (size_t i = 0U; i < 8U; ++i)
                inputCv[i] = keyWords_[i];
            counter   = 0ULL;
            blockLen  = static_cast<uint32_t>(kBlockLen);
            rootFlags = flags_ | kFlagParent;
        }
        uint32_t words[8] {};
        const uint64_t rootMeta[3] { counter, static_cast<uint64_t>(blockLen),
            static_cast<uint64_t>(rootFlags | kFlagRoot) };
        compress(inputCv, rootBlock, rootMeta, words);
        for (size_t i = 0U; i < 8U; ++i)
            ChaCha20Block::storeLe32(out + (i * 4U), words[i]);
        clear();
    }

    /// @brief Zero all internal key, buffer, and Merkle stack bytes.
    void clear() noexcept
    {
        const size_t stackDepth = (maxStackLen_ <= 54U) ? maxStackLen_ : 54U;
        ChaCha20Block::wipeSecret(cv_, sizeof(cv_));
        ChaCha20Block::wipeSecret(keyWords_, sizeof(keyWords_));
        ChaCha20Block::wipeSecret(block_, sizeof(block_));
        if (stackDepth > 0U) {
            ChaCha20Block::wipeSecret(cvStack_, stackDepth * sizeof(cvStack_[0]));
        }
        blockLen_         = 0U;
        blocksCompressed_ = 0U;
        chunkCounter_     = 0ULL;
        stackLen_         = 0U;
        maxStackLen_      = 0U;
        flags_            = 0U;
        dirty_            = false;
    }

private:
    /// @brief `BLAKE3` block length in bytes.
    static constexpr size_t kBlockLen = 64U;
    /// @brief `BLAKE3` chunk length in bytes.
    static constexpr size_t kChunkLen = 1024U;
    /// @brief Domain flag marking the first block of a chunk.
    static constexpr uint32_t kFlagChunkStart = 1U;
    /// @brief Domain flag marking the last block of a chunk.
    static constexpr uint32_t kFlagChunkEnd = 2U;
    /// @brief Domain flag marking a parent node compression.
    static constexpr uint32_t kFlagParent = 4U;
    /// @brief Domain flag marking the final root output compression.
    static constexpr uint32_t kFlagRoot = 8U;
    /// @brief Domain flag enabling keyed `MAC` mode.
    static constexpr uint32_t kFlagKeyedHash = 16U;

    /// @brief Official `BLAKE3` initialisation vector words.
    static constexpr uint32_t kIv[8] {
        0x6A09E667U,
        0xBB67AE85U,
        0x3C6EF372U,
        0xA54FF53AU,
        0x510E527FU,
        0x9B05688CU,
        0x1F83D9ABU,
        0x5BE0CD19U,
    };

    /// @brief Rotate a 32-bit word right by `bits` positions.
    /// @param v Input word.
    /// @param bits Rotation count in `[1, 31]`.
    /// @return Rotated word.
    static constexpr uint32_t rotr32(uint32_t v, uint32_t bits) noexcept
    {
        return (v >> bits) | (v << (32U - bits));
    }

    /// @brief Execute one `BLAKE3` mixing quarter-round `G`.
    /// @param state 16-word compression state.
    /// @param idx Four-element tuple of state indices.
    /// @param mx First message word.
    /// @param my Second message word.
    VICTORIOS_ALLOW_UNSIGNED_WRAP
    static constexpr void mixG(uint32_t state[16], const uint8_t idx[4], uint32_t mx, uint32_t my) noexcept
    {
        uint32_t a    = state[idx[0]];
        uint32_t b    = state[idx[1]];
        uint32_t c    = state[idx[2]];
        uint32_t d    = state[idx[3]];
        a             = a + b + mx;
        d             = rotr32(d ^ a, 16U);
        c             = c + d;
        b             = rotr32(b ^ c, 12U);
        a             = a + b + my;
        d             = rotr32(d ^ a, 8U);
        c             = c + d;
        b             = rotr32(b ^ c, 7U);
        state[idx[0]] = a;
        state[idx[1]] = b;
        state[idx[2]] = c;
        state[idx[3]] = d;
    }

    /// @brief Execute one full 7-round `BLAKE3` compression function.
    /// @param cv Input chaining value (8 words).
    /// @param block 64-byte input message block.
    /// @param meta Packed `{counter, blockLen, flags}` metadata words.
    /// @param outCv Output 8-word chaining value.
    static void compress(
        const uint32_t cv[8], const uint8_t block[64], const uint64_t meta[3], uint32_t outCv[8]) noexcept
    {
        const uint64_t counter  = meta[0];
        const uint32_t blockLen = static_cast<uint32_t>(meta[1]);
        const uint32_t flags    = static_cast<uint32_t>(meta[2]);
        // clang-format off
        static constexpr uint8_t kPerm[16] { 2U, 6U, 3U, 10U, 7U, 0U, 4U, 13U, 1U, 11U, 12U, 5U, 9U, 14U, 15U, 8U };
        static constexpr uint8_t kIdx[8][4] { { 0U, 4U, 8U, 12U }, { 1U, 5U, 9U, 13U }, { 2U, 6U, 10U, 14U },
            { 3U, 7U, 11U, 15U }, { 0U, 5U, 10U, 15U }, { 1U, 6U, 11U, 12U }, { 2U, 7U, 8U, 13U }, { 3U, 4U, 9U, 14U } };
        // clang-format on
        uint32_t m[16] {};
        for (size_t i = 0U; i < 16U; ++i)
            m[i] = ChaCha20Block::loadLe32(block + (i * 4U));
        // clang-format off
        uint32_t s[16] { cv[0], cv[1], cv[2], cv[3], cv[4], cv[5], cv[6], cv[7], kIv[0], kIv[1], kIv[2], kIv[3],
            static_cast<uint32_t>(counter & 0xFFFFFFFFULL), static_cast<uint32_t>(counter >> 32U), blockLen, flags };
        // clang-format on
        for (size_t round = 0U; round < 7U; ++round) {
            for (size_t j = 0U; j < 8U; ++j)
                mixG(s, kIdx[j], m[j * 2U], m[(j * 2U) + 1U]);
            uint32_t nextM[16] {};
            for (size_t j = 0U; j < 16U; ++j)
                nextM[j] = m[kPerm[j]];
            for (size_t j = 0U; j < 16U; ++j)
                m[j] = nextM[j];
        }
        for (size_t i = 0U; i < 8U; ++i)
            outCv[i] = s[i] ^ s[i + 8U];
        ChaCha20Block::wipeSecret(m, sizeof(m));
        ChaCha20Block::wipeSecret(s, sizeof(s));
    }

    /// @brief Return total bytes absorbed into the active chunk.
    /// @return Byte count in `[0, 1024]`.
    constexpr size_t chunkBytes() const noexcept
    {
        return (static_cast<size_t>(blocksCompressed_) * kBlockLen) + blockLen_;
    }

    /// @brief Reset chunk-local buffer and counters for a new chunk index.
    /// @param counter New chunk index.
    void resetChunk(uint64_t counter) noexcept
    {
        for (size_t i = 0U; i < 8U; ++i)
            cv_[i] = keyWords_[i];
        chunkCounter_     = counter;
        blocksCompressed_ = 0U;
        blockLen_         = 0U;
        ChaCha20Block::wipeSecret(block_, sizeof(block_));
    }

    /// @brief Compress the last block of the current chunk into a chaining value.
    /// @param outCv Output 8-word chaining value.
    /// @param isRoot True when adding the root output flag.
    void compressChunkOutput(uint32_t outCv[8], bool isRoot) const noexcept
    {
        uint32_t f = flags_ | kFlagChunkEnd;
        if (blocksCompressed_ == 0U)
            f |= kFlagChunkStart;
        if (isRoot)
            f |= kFlagRoot;
        const uint64_t meta[3] { chunkCounter_, static_cast<uint64_t>(blockLen_), static_cast<uint64_t>(f) };
        compress(cv_, block_, meta, outCv);
    }

    /// @brief Push a completed chunk chaining value onto the Merkle stack and merge full subtrees.
    /// @param newCv Completed chunk chaining value.
    /// @param totalChunks Total chunks completed so far.
    void addChunkChainingValue(uint32_t newCv[8], uint64_t totalChunks) noexcept
    {
        while (((totalChunks & 1ULL) == 0ULL) && (stackLen_ > 0U)) {
            --stackLen_;
            uint8_t parentBlock[kBlockLen] {};
            for (size_t i = 0U; i < 8U; ++i)
                ChaCha20Block::storeLe32(parentBlock + (i * 4U), cvStack_[stackLen_][i]);
            for (size_t i = 0U; i < 8U; ++i)
                ChaCha20Block::storeLe32(parentBlock + 32U + (i * 4U), newCv[i]);
            const uint64_t meta[3] { 0ULL, static_cast<uint64_t>(kBlockLen),
                static_cast<uint64_t>(flags_ | kFlagParent) };
            compress(keyWords_, parentBlock, meta, newCv);
            totalChunks >>= 1U;
        }
        if (stackLen_ < 54U) {
            for (size_t i = 0U; i < 8U; ++i)
                cvStack_[stackLen_][i] = newCv[i];
            ++stackLen_;
            if (stackLen_ > maxStackLen_) {
                maxStackLen_ = stackLen_;
            }
        }
    }

    /// @brief Current chunk chaining value.
    uint32_t cv_[8] { kIv[0], kIv[1], kIv[2], kIv[3], kIv[4], kIv[5], kIv[6], kIv[7] };
    /// @brief Initial chaining words (IV or keyed hash key).
    uint32_t keyWords_[8] { kIv[0], kIv[1], kIv[2], kIv[3], kIv[4], kIv[5], kIv[6], kIv[7] };
    /// @brief Active 64-byte input block buffer.
    uint8_t block_[kBlockLen] {};
    /// @brief Number of valid bytes stored in `block_`.
    size_t blockLen_ { 0U };
    /// @brief Completed 64-byte blocks compressed in the current chunk.
    uint32_t blocksCompressed_ { 0U };
    /// @brief Zero-based index of the active chunk.
    uint64_t chunkCounter_ { 0ULL };
    /// @brief Domain separation flags applied to all compressions.
    uint32_t flags_ { 0U };
    /// @brief Merkle stack holding up to 54 subtree chaining values.
    uint32_t cvStack_[54][8] {};
    /// @brief Active depth of `cvStack_`.
    size_t stackLen_ { 0U };
    /// @brief Highest depth written into `cvStack_` since the last `clear()`.
    size_t maxStackLen_ { 0U };
    /// @brief True when internal key, buffer, or chaining state requires zeroing.
    bool dirty_ { true };
};

/// @brief Compute an unkeyed 32-byte `BLAKE3` digest.
/// @param input Input message span.
/// @param out Output buffer receiving 32 digest bytes.
/// @satisfies VICTORIOS-CRYPTO-001-03
inline void blake3Hash(victorios::types::Span<const uint8_t> input, uint8_t out[kBlake3OutBytes]) noexcept
{
    Blake3Hasher hasher;
    hasher.update(input);
    hasher.finalize(out);
}

/// @brief Compute a keyed 32-byte `BLAKE3` message authentication tag.
/// @param key 32-byte secret key.
/// @param input Input message span.
/// @param out Output buffer receiving 32 tag bytes.
/// @satisfies VICTORIOS-CRYPTO-001-03
inline void blake3KeyedHash(const uint8_t key[kBlake3KeyBytes], victorios::types::Span<const uint8_t> input,
    uint8_t out[kBlake3OutBytes]) noexcept
{
    Blake3Hasher hasher;
    hasher.initKeyed(key);
    hasher.update(input);
    hasher.finalize(out);
}

/// @brief Constant-time helper operations for `SipHash`-2-4.
/// @satisfies VICTORIOS-CRYPTO-001-03
struct SipHashOps {
    /// @brief Rotate a 64-bit word left by a fixed bit count.
    /// @param v Input 64-bit word.
    /// @param b Bit rotation count in `1..63`.
    /// @return Rotated 64-bit word.
    static constexpr uint64_t rotl64(uint64_t v, uint32_t b) noexcept
    {
        return (v << b) | (v >> (64U - b));
    }

    /// @brief Apply one constant-time `SipRound` permutation to four state words.
    /// @param v0 First state word.
    /// @param v1 Second state word.
    /// @param v2 Third state word.
    /// @param v3 Fourth state word.
    VICTORIOS_ALLOW_UNSIGNED_WRAP
    static constexpr void round(uint64_t& v0, uint64_t& v1, uint64_t& v2, uint64_t& v3) noexcept
    {
        v0 += v1;
        v1 = rotl64(v1, 13U) ^ v0;
        v0 = rotl64(v0, 32U);
        v2 += v3;
        v3 = rotl64(v3, 16U) ^ v2;
        v0 += v3;
        v3 = rotl64(v3, 21U) ^ v0;
        v2 += v1;
        v1 = rotl64(v1, 17U) ^ v2;
        v2 = rotl64(v2, 32U);
    }
};

/// @brief Compute a constant-time `SipHash`-2-4 tag from two 64-bit key words.
/// @param k0 First 64-bit key word.
/// @param k1 Second 64-bit key word.
/// @param input Input byte span.
/// @return 64-bit `SipHash`-2-4 tag.
/// @satisfies VICTORIOS-CRYPTO-001-03
VICTORIOS_ALLOW_UNSIGNED_WRAP
inline uint64_t sipHash24Keyed(uint64_t k0, uint64_t k1, victorios::types::Span<const uint8_t> input) noexcept
{
    uint64_t v0      = k0 ^ 0x736F6D6570736575ULL;
    uint64_t v1      = k1 ^ 0x646F72616E646F6DULL;
    uint64_t v2      = k0 ^ 0x6C7967656E657261ULL;
    uint64_t v3      = k1 ^ 0x7465646279746573ULL;
    const size_t rem = input.size() & 7U;
    const size_t end = input.size() - rem;
    for (size_t i = 0U; i < end; i += 8U) {
        uint64_t m = 0ULL;
        for (size_t j = 0U; j < 8U; ++j)
            m |= static_cast<uint64_t>(input[i + j]) << (j * 8U);
        v3 ^= m;
        SipHashOps::round(v0, v1, v2, v3);
        SipHashOps::round(v0, v1, v2, v3);
        v0 ^= m;
    }
    uint64_t tail = static_cast<uint64_t>(input.size() & 0xFFU) << 56U;
    for (size_t j = 0U; j < rem; ++j)
        tail |= static_cast<uint64_t>(input[end + j]) << (j * 8U);
    v3 ^= tail;
    SipHashOps::round(v0, v1, v2, v3);
    SipHashOps::round(v0, v1, v2, v3);
    v0 ^= tail;
    v2 ^= 0xFFULL;
    for (size_t r = 0U; r < 4U; ++r)
        SipHashOps::round(v0, v1, v2, v3);
    return v0 ^ v1 ^ v2 ^ v3;
}

/// @brief Compute a constant-time `SipHash`-2-4 tag from a 16-byte little-endian key.
/// @param key 16-byte secret key.
/// @param input Input byte span.
/// @return 64-bit `SipHash`-2-4 tag.
/// @satisfies VICTORIOS-CRYPTO-001-03
inline uint64_t sipHash24(const uint8_t key[kSipHashKeyBytes], victorios::types::Span<const uint8_t> input) noexcept
{
    if (key == nullptr)
        return 0ULL;
    const uint64_t k0 = static_cast<uint64_t>(ChaCha20Block::loadLe32(key))
        | (static_cast<uint64_t>(ChaCha20Block::loadLe32(key + 4U)) << 32U);
    const uint64_t k1 = static_cast<uint64_t>(ChaCha20Block::loadLe32(key + 8U))
        | (static_cast<uint64_t>(ChaCha20Block::loadLe32(key + 12U)) << 32U);
    return sipHash24Keyed(k0, k1, input);
}

} // namespace victorios::crypto
