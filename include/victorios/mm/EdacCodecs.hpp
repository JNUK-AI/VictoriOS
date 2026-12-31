#pragma once

#include <stddef.h>
#include <stdint.h>

/// @brief Software random-access memory error-detection and correction codecs.
namespace victorios::mm {

/// @brief Number of 64-bit words stored inside a standard 4 kB memory page.
inline constexpr size_t kEdacWordsPerPage4K = 512U;

/// @brief Byte size of one 4 kB page protected by software `EDAC`.
inline constexpr size_t kEdacPageBytes4K = 4096U;

/// @brief Result returned by software `EDAC` verification and decoding operations.
/// @satisfies VICTORIOS-EDAC-001-01
enum class EdacStatus : uint8_t {
    /// @brief No bit error was detected in the protected data or parity.
    Clean = 0U,
    /// @brief A single-bit or replica-backed error was detected and repaired.
    Corrected = 1U,
    /// @brief An uncorrectable multi-bit or integrity error was detected.
    Uncorrectable = 2U
};

/// @brief Pure Castagnoli `CRC32C` checksum helper using reflected polynomial `0x82F63B78`.
/// @satisfies VICTORIOS-EDAC-001-01
class Crc32c {
public:
    /// @brief Reflected Castagnoli `CRC32C` generator polynomial.
    static constexpr uint32_t kPolynomial = 0x82F63B78U;

    /// @brief Update a running `CRC32C` state with one input byte using table lookup.
    /// @param state Running inverted `CRC32C` accumulator.
    /// @param byte Next input byte to fold into the checksum.
    /// @return Updated accumulator value.
    static constexpr uint32_t stepByte(uint32_t state, uint8_t byte) noexcept
    {
        return (state >> 8U) ^ kTables.t[0][(state ^ static_cast<uint32_t>(byte)) & 0xFFU];
    }

    /// @brief Update a running `CRC32C` state with one little-endian 32-bit word.
    /// @param state Running inverted `CRC32C` accumulator.
    /// @param word Next little-endian 32-bit input word.
    /// @return Updated accumulator value.
    static constexpr uint32_t stepWord32(uint32_t state, uint32_t word) noexcept
    {
        const uint32_t x = state ^ word;
        return kTables.t[3][x & 0xFFU] ^ kTables.t[2][(x >> 8U) & 0xFFU] ^ kTables.t[1][(x >> 16U) & 0xFFU]
            ^ kTables.t[0][(x >> 24U) & 0xFFU];
    }

    /// @brief Compute the `CRC32C` checksum of a byte buffer using slicing-by-4 lookup.
    /// @param data Pointer to input bytes, or `nullptr` for empty input.
    /// @param len Number of bytes to checksum.
    /// @return Final 32-bit `CRC32C` digest, or `0` when `data` is null and `len` is zero.
    static constexpr uint32_t compute(const uint8_t* data, size_t len) noexcept
    {
        if (data == nullptr)
            return 0U;
        uint32_t crc           = 0xFFFFFFFFU;
        size_t i               = 0U;
        const size_t wordLimit = len & ~static_cast<size_t>(3U);
        while (i < wordLimit) {
            const uint32_t word = static_cast<uint32_t>(data[i]) | (static_cast<uint32_t>(data[i + 1U]) << 8U)
                | (static_cast<uint32_t>(data[i + 2U]) << 16U) | (static_cast<uint32_t>(data[i + 3U]) << 24U);
            crc = stepWord32(crc, word);
            i += 4U;
        }
        while (i < len) {
            crc = stepByte(crc, data[i]);
            ++i;
        }
        return ~crc;
    }

    /// @brief Compute the `CRC32C` checksum of little-endian 64-bit words without byte aliasing.
    /// @param words Pointer to input 64-bit words, or `nullptr` for empty input.
    /// @param wordCount Number of 64-bit words to checksum.
    /// @return Final 32-bit `CRC32C` digest, or `0` when `words` is null.
    static constexpr uint32_t computeWords(const uint64_t* words, size_t wordCount) noexcept
    {
        if (words == nullptr)
            return 0U;
        uint32_t crc = 0xFFFFFFFFU;
        for (size_t i = 0U; i < wordCount; ++i) {
            const uint64_t word = words[i];
            crc                 = stepWord32(crc, static_cast<uint32_t>(word & 0xFFFFFFFFULL));
            crc                 = stepWord32(crc, static_cast<uint32_t>(word >> 32U));
        }
        return ~crc;
    }

    /// @brief Compute the `CRC32C` checksum of a 4 kB page buffer.
    /// @param page Pointer to a 4096-byte page buffer.
    /// @return Final 32-bit `CRC32C` digest, or `0` when `page` is null.
    static uint32_t computePage4K(const void* page) noexcept
    {
        if (page == nullptr)
            return 0U;
        return compute(static_cast<const uint8_t*>(page), kEdacPageBytes4K);
    }

private:
    /// @brief Slicing-by-4 lookup table container for Castagnoli `CRC32C`.
    /// @satisfies VICTORIOS-EDAC-001-01
    struct SlicingTables {
        /// @brief Four 256-entry lookup tables indexed by byte lane.
        uint32_t t[4][256];
    };

    /// @brief Precomputed Slicing-by-4 lookup tables for fast `CRC32C`.
    static constexpr SlicingTables kTables = []() consteval noexcept {
        SlicingTables tables {};
        for (uint32_t i = 0U; i < 256U; ++i) {
            uint32_t crc = i;
            for (unsigned int b = 0U; b < 8U; ++b) {
                crc = ((crc & 1U) != 0U) ? ((crc >> 1U) ^ kPolynomial) : (crc >> 1U);
            }
            tables.t[0][i] = crc;
        }
        for (uint32_t i = 0U; i < 256U; ++i) {
            uint32_t crc = tables.t[0][i];
            for (size_t s = 1U; s < 4U; ++s) {
                crc            = tables.t[0][crc & 0xFFU] ^ (crc >> 8U);
                tables.t[s][i] = crc;
            }
        }
        return tables;
    }();
};

/// @brief Extended Hamming `(72,64)` single-error correction and double-error detection codec.
/// @satisfies VICTORIOS-EDAC-001-01
class SecDed64 {
public:
    /// @brief Number of Hamming parity bits covering codeword positions `1..71`.
    static constexpr size_t kHammingBits = 7U;

    /// @brief Maximum valid non-zero syndrome index for a 72-bit codeword.
    static constexpr uint8_t kMaxCodewordPos = 71U;

    /// @brief Overall even-parity bit position inside the 8-bit `ECC` check byte.
    static constexpr uint8_t kOverallParityMask = 0x80U;

    /// @brief Sentinel marking non-data positions in `posToDataBit`.
    static constexpr uint8_t kNoDataBit = 0xFFU;

    /// @brief Compute the Hamming codeword position `3..71` holding data bit `bitIdx`.
    /// @param bitIdx Zero-based data bit index in `[0, 63]`.
    /// @return Codeword position in `[3, 71]` skipping powers of two.
    static constexpr uint8_t dataBitToPos(size_t bitIdx) noexcept
    {
        size_t seen = 0U;
        for (uint8_t pos = 3U; pos <= kMaxCodewordPos; ++pos) {
            if ((pos & (pos - 1U)) == 0U)
                continue;
            if (seen == bitIdx)
                return pos;
            ++seen;
        }
        return kNoDataBit;
    }

    /// @brief Map a Hamming codeword position `0..71` back to its data bit index.
    /// @param pos Codeword position in `[0, 71]`.
    /// @return Data bit index in `[0, 63]`, or `kNoDataBit` for parity or invalid positions.
    static constexpr uint8_t posToDataBit(uint8_t pos) noexcept
    {
        if ((pos < 3U) || (pos > kMaxCodewordPos) || ((pos & (pos - 1U)) == 0U))
            return kNoDataBit;
        uint8_t idx = 0U;
        for (uint8_t p = 3U; p < pos; ++p) {
            if ((p & (p - 1U)) != 0U)
                ++idx;
        }
        return idx;
    }

    /// @brief Compute the 64-bit mask of data bits covered by Hamming parity bit `parityIdx`.
    /// @param parityIdx Zero-based parity index in `[0, 6]`.
    /// @return Bitmask of covered data bits.
    static constexpr uint64_t parityMask(size_t parityIdx) noexcept
    {
        return parityIdx < kHammingBits ? kParityMasks[parityIdx] : 0ULL;
    }

    /// @brief Compute even parity (`0` or `1`) across all 64 bits of `value`.
    /// @param value Input 64-bit word.
    /// @return `1` when `value` contains an odd number of set bits, else `0`.
    static constexpr uint8_t parity64(uint64_t value) noexcept
    {
        uint64_t v = value;
        v ^= v >> 32U;
        v ^= v >> 16U;
        v ^= v >> 8U;
        return parity8(static_cast<uint8_t>(v & 0xFFULL));
    }

    /// @brief Compute even parity (`0` or `1`) across all 8 bits of `value`.
    /// @param value Input 8-bit check byte.
    /// @return `1` when `value` contains an odd number of set bits, else `0`.
    static constexpr uint8_t parity8(uint8_t value) noexcept
    {
        const unsigned int v   = static_cast<unsigned int>(value);
        const unsigned int nib = (v ^ (v >> 4U)) & 0x0FU;
        return static_cast<uint8_t>((0x6996U >> nib) & 1U);
    }

    /// @brief Encode a 64-bit word into an 8-bit extended Hamming `(72,64)` check byte.
    /// @param data Input 64-bit data word.
    /// @return Encoded check byte with Hamming bits in `[6:0]` and overall parity in bit `7`.
    static constexpr uint8_t encode(uint64_t data) noexcept
    {
        if (data == 0ULL)
            return 0U;
        unsigned int ecc = 0U;
        for (size_t p = 0U; p < kHammingBits; ++p) {
            if (parity64(data & kParityMasks[p]) != 0U)
                ecc |= (1U << p);
        }
        const unsigned int overall
            = static_cast<unsigned int>(parity64(data)) ^ static_cast<unsigned int>(parity8(static_cast<uint8_t>(ecc)));
        if (overall != 0U)
            ecc |= static_cast<unsigned int>(kOverallParityMask);
        return static_cast<uint8_t>(ecc);
    }

    /// @brief Verify and repair a 64-bit word and its 8-bit `SECDED` check byte.
    /// @param data In/out data word repaired on single-bit error.
    /// @param ecc In/out check byte repaired on single-bit parity error.
    /// @return `Clean`, `Corrected`, or `Uncorrectable`.
    static constexpr EdacStatus decode(uint64_t& data, uint8_t& ecc) noexcept
    {
        if ((data == 0ULL) && (ecc == 0U))
            return EdacStatus::Clean;
        const unsigned int expected = static_cast<unsigned int>(encode(data));
        const unsigned int eccBits  = static_cast<unsigned int>(ecc);
        const unsigned int diff     = eccBits ^ expected;
        const uint8_t syn           = static_cast<uint8_t>(diff & 0x7FU);
        const unsigned int overall  = static_cast<unsigned int>(parity8(static_cast<uint8_t>(diff)));
        if ((syn == 0U) && (overall == 0U))
            return EdacStatus::Clean;
        if ((syn == 0U) && (overall != 0U)) {
            ecc = static_cast<uint8_t>(eccBits ^ static_cast<unsigned int>(kOverallParityMask));
            return EdacStatus::Corrected;
        }
        if (overall == 0U)
            return EdacStatus::Uncorrectable;
        return applySingleBitCorrection(syn, data, ecc);
    }

    /// @brief Encode `wordCount` 64-bit words into `ECC` check bytes.
    /// @param words Source word array.
    /// @param eccOut Destination check-byte array.
    /// @param wordCount Number of 64-bit words to encode.
    static void encodeWords(const uint64_t* words, uint8_t* eccOut, size_t wordCount) noexcept
    {
        if ((words == nullptr) || (eccOut == nullptr))
            return;
        for (size_t i = 0U; i < wordCount; ++i)
            eccOut[i] = encode(words[i]);
    }

    /// @brief Verify and repair `wordCount` 64-bit words in place.
    /// @param words In/out word array.
    /// @param eccInOut In/out check-byte array.
    /// @param wordCount Number of 64-bit words to verify.
    /// @param outCorrected Output count of repaired single-bit words.
    /// @param outUncorrectable Output count of uncorrectable words.
    /// @return Worst status observed across the words.
    static EdacStatus decodeWords(uint64_t* words, uint8_t* eccInOut, size_t wordCount, uint32_t& outCorrected,
        uint32_t& outUncorrectable) noexcept
    {
        outCorrected     = 0U;
        outUncorrectable = 0U;
        if ((words == nullptr) || (eccInOut == nullptr))
            return EdacStatus::Uncorrectable;
        EdacStatus worst = EdacStatus::Clean;
        for (size_t i = 0U; i < wordCount; ++i) {
            const EdacStatus st = decode(words[i], eccInOut[i]);
            if (st == EdacStatus::Corrected) {
                ++outCorrected;
                if (worst == EdacStatus::Clean)
                    worst = EdacStatus::Corrected;
            } else if (st == EdacStatus::Uncorrectable) {
                ++outUncorrectable;
                worst = EdacStatus::Uncorrectable;
            } else {
                // Clean word.
            }
        }
        return worst;
    }

    /// @brief Encode all 512 64-bit words of a 4 kB page into 512 `ECC` check bytes.
    /// @param words Source 512-word page array.
    /// @param eccOut Destination 512-byte check array.
    static void encodePage4K(const uint64_t* words, uint8_t* eccOut) noexcept
    {
        encodeWords(words, eccOut, kEdacWordsPerPage4K);
    }

    /// @brief Verify and repair all 512 64-bit words of a 4 kB page in place.
    /// @param words In/out 512-word page array.
    /// @param eccInOut In/out 512-byte check array.
    /// @param outCorrected Output count of repaired single-bit words.
    /// @param outUncorrectable Output count of uncorrectable words.
    /// @return Worst status observed across the page.
    static EdacStatus decodePage4K(
        uint64_t* words, uint8_t* eccInOut, uint32_t& outCorrected, uint32_t& outUncorrectable) noexcept
    {
        return decodeWords(words, eccInOut, kEdacWordsPerPage4K, outCorrected, outUncorrectable);
    }

private:
    /// @brief Flip the single offending bit identified by an odd-parity syndrome.
    /// @param syn Non-zero 7-bit Hamming syndrome.
    /// @param data In/out data word.
    /// @param ecc In/out check byte.
    /// @return `Corrected` for a valid codeword position, else `Uncorrectable`.
    static constexpr EdacStatus applySingleBitCorrection(uint8_t syn, uint64_t& data, uint8_t& ecc) noexcept
    {
        if (syn > kMaxCodewordPos)
            return EdacStatus::Uncorrectable;
        if ((syn & (syn - 1U)) == 0U) {
            ecc = static_cast<uint8_t>(static_cast<unsigned int>(ecc) ^ static_cast<unsigned int>(syn));
            return EdacStatus::Corrected;
        }
        const uint8_t bitIdx = kPosToDataBit[syn];
        if (bitIdx >= 64U)
            return EdacStatus::Uncorrectable;
        data ^= (1ULL << static_cast<unsigned int>(bitIdx));
        return EdacStatus::Corrected;
    }

    /// @brief Precomputed Hamming `(72,64)` data parity masks.
    static constexpr uint64_t kParityMasks[kHammingBits] = {
        0xAB55555556AAAD5BULL,
        0xCD9999999B33366DULL,
        0xF1E1E1E1E3C3C78EULL,
        0x01FE01FE03FC07F0ULL,
        0x01FFFE0003FFF800ULL,
        0x01FFFFFFFC000000ULL,
        0xFE00000000000000ULL,
    };

    /// @brief Precomputed reverse lookup mapping codeword positions `0..71` to data bit indices.
    static constexpr uint8_t kPosToDataBit[72] = {
        255U,
        255U,
        255U,
        0U,
        255U,
        1U,
        2U,
        3U,
        255U,
        4U,
        5U,
        6U,
        7U,
        8U,
        9U,
        10U,
        255U,
        11U,
        12U,
        13U,
        14U,
        15U,
        16U,
        17U,
        18U,
        19U,
        20U,
        21U,
        22U,
        23U,
        24U,
        25U,
        255U,
        26U,
        27U,
        28U,
        29U,
        30U,
        31U,
        32U,
        33U,
        34U,
        35U,
        36U,
        37U,
        38U,
        39U,
        40U,
        41U,
        42U,
        43U,
        44U,
        45U,
        46U,
        47U,
        48U,
        49U,
        50U,
        51U,
        52U,
        53U,
        54U,
        55U,
        56U,
        255U,
        57U,
        58U,
        59U,
        60U,
        61U,
        62U,
        63U,
    };
};

/// @brief Inline `SECDED`-protected wrapper for small trivially copyable kernel objects.
/// @tparam T Trivially copyable object type with size at most `64` bytes.
/// @satisfies VICTORIOS-EDAC-001-01
template <typename T> class EccProtected {
public:
    static_assert(__is_trivially_copyable(T), "EccProtected requires a trivially copyable type");
    static_assert((sizeof(T) > 0U) && (sizeof(T) <= 64U), "EccProtected size must be between 1 and 64 bytes");

    /// @brief Number of 64-bit storage words backing `T`.
    static constexpr size_t kWordCount
        = (sizeof(T) / sizeof(uint64_t)) + ((sizeof(T) % sizeof(uint64_t)) != 0U ? 1U : 0U);

    /// @brief Construct a zero-initialised protected object with valid even-parity `SECDED` bytes.
    constexpr EccProtected() noexcept = default;

    /// @brief Encode and store a new value inside this protected wrapper.
    /// @param value Source value copied into the `SECDED`-protected word array.
    void write(const T& value) noexcept
    {
        for (size_t i = 0U; i < kWordCount; ++i)
            m_words[i] = 0ULL;
        __builtin_memcpy(m_words, &value, sizeof(T));
        for (size_t i = 0U; i < kWordCount; ++i)
            m_ecc[i] = SecDed64::encode(m_words[i]);
    }

    /// @brief Verify, heal in place, and copy out the protected object.
    /// @param outValue Destination object populated when status is not `Uncorrectable`.
    /// @return Worst `EdacStatus` observed across all backing words.
    EdacStatus read(T& outValue) noexcept
    {
        EdacStatus worst = EdacStatus::Clean;
        for (size_t i = 0U; i < kWordCount; ++i) {
            const EdacStatus st = SecDed64::decode(m_words[i], m_ecc[i]);
            if (st == EdacStatus::Uncorrectable)
                return EdacStatus::Uncorrectable;
            if (st == EdacStatus::Corrected)
                worst = EdacStatus::Corrected;
        }
        __builtin_memcpy(&outValue, m_words, sizeof(T));
        return worst;
    }

    /// @brief Return a mutable word pointer for controlled fault-injection testing.
    /// @param idx Word index strictly less than `kWordCount`.
    /// @return Pointer to raw word storage, or `nullptr` when out of bounds.
    // misra-cpp23-exempt: MISRA-M23-019 (constexpr-cpp23) - returns mutable pointer for fault-injection testing
    uint64_t* rawWordPtrForFaultTest(size_t idx) noexcept
    {
        return idx < kWordCount ? &m_words[idx] : nullptr;
    }

private:
    /// @brief Backing 64-bit data words.
    uint64_t m_words[kWordCount] {};
    /// @brief Hamming `(72,64)` check bytes corresponding one-to-one with `m_words`.
    uint8_t m_ecc[kWordCount] {};
};

} // namespace victorios::mm
