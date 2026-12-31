#include "lineedit/Sha256.hpp"

#include <array>
#include <cstdint>
#include <fstream>

namespace lineedit {

namespace {

/// @brief Round constants from the Secure Hash Standard (`SHA-256`, section 4.2.2).
constexpr std::array<std::uint32_t, 64U> kRoundConstants {
    0x428a2f98U,
    0x71374491U,
    0xb5c0fbcfU,
    0xe9b5dba5U,
    0x3956c25bU,
    0x59f111f1U,
    0x923f82a4U,
    0xab1c5ed5U,
    0xd807aa98U,
    0x12835b01U,
    0x243185beU,
    0x550c7dc3U,
    0x72be5d74U,
    0x80deb1feU,
    0x9bdc06a7U,
    0xc19bf174U,
    0xe49b69c1U,
    0xefbe4786U,
    0x0fc19dc6U,
    0x240ca1ccU,
    0x2de92c6fU,
    0x4a7484aaU,
    0x5cb0a9dcU,
    0x76f988daU,
    0x983e5152U,
    0xa831c66dU,
    0xb00327c8U,
    0xbf597fc7U,
    0xc6e00bf3U,
    0xd5a79147U,
    0x06ca6351U,
    0x14292967U,
    0x27b70a85U,
    0x2e1b2138U,
    0x4d2c6dfcU,
    0x53380d13U,
    0x650a7354U,
    0x766a0abbU,
    0x81c2c92eU,
    0x92722c85U,
    0xa2bfe8a1U,
    0xa81a664bU,
    0xc24b8b70U,
    0xc76c51a3U,
    0xd192e819U,
    0xd6990624U,
    0xf40e3585U,
    0x106aa070U,
    0x19a4c116U,
    0x1e376c08U,
    0x2748774cU,
    0x34b0bcb5U,
    0x391c0cb3U,
    0x4ed8aa4aU,
    0x5b9cca4fU,
    0x682e6ff3U,
    0x748f82eeU,
    0x78a5636fU,
    0x84c87814U,
    0x8cc70208U,
    0x90befffaU,
    0xa4506cebU,
    0xbef9a3f7U,
    0xc67178f2U,
};

/// @brief Right-rotate a 32-bit unsigned word by `shift` bits.
/// @param[in] value Input word.
/// @param[in] shift Rotation count in `[1, 31]`.
/// @return Rotated 32-bit value.
/// @satisfies VICTORIOS-LINEEDIT-002
[[nodiscard]] constexpr std::uint32_t rotr32(std::uint32_t value, std::uint32_t shift) noexcept
{
    return (value >> shift) | (value << (32U - shift));
}

/// @brief Load one big-endian 32-bit unsigned integer from `block` at `offset`.
/// @param[in] block Pointer to 64-byte message block.
/// @param[in] offset Byte offset divisible by 4.
/// @return Decoded 32-bit word.
/// @satisfies VICTORIOS-LINEEDIT-002
[[nodiscard]] constexpr std::uint32_t readBe32(const std::uint8_t* block, std::size_t offset) noexcept
{
    const std::uint32_t b0 { static_cast<std::uint32_t>(block[offset]) };
    const std::uint32_t b1 { static_cast<std::uint32_t>(block[offset + 1U]) };
    const std::uint32_t b2 { static_cast<std::uint32_t>(block[offset + 2U]) };
    const std::uint32_t b3 { static_cast<std::uint32_t>(block[offset + 3U]) };
    return (b0 << 24U) | (b1 << 16U) | (b2 << 8U) | b3;
}

/// @brief Compute 32-bit modular addition without triggering unsigned-overflow sanitisers.
/// @param[in] lhs Left-hand operand.
/// @param[in] rhs Right-hand operand.
/// @return Sum modulo `2^32`.
/// @satisfies VICTORIOS-LINEEDIT-002
[[nodiscard]] constexpr std::uint32_t addMod32(std::uint32_t lhs, std::uint32_t rhs) noexcept
{
    const std::uint64_t sum { static_cast<std::uint64_t>(lhs) + static_cast<std::uint64_t>(rhs) };
    return static_cast<std::uint32_t>(sum & 0xFFFFFFFFULL);
}

/// @brief Compress one 64-byte message block into the running digest state.
/// @param[in,out] state Running 8-word hash state.
/// @param[in] block Input 64-byte message block.
/// @satisfies VICTORIOS-LINEEDIT-002
void compressBlock(std::array<std::uint32_t, 8U>& state, const std::uint8_t* block) noexcept
{
    std::array<std::uint32_t, 64U> schedule {};
    for (std::size_t i { 0U }; i < 16U; ++i) {
        schedule[i] = readBe32(block, i * 4U);
    }
    for (std::size_t i { 16U }; i < 64U; ++i) {
        const std::uint32_t s0 { rotr32(schedule[i - 15U], 7U) ^ rotr32(schedule[i - 15U], 18U)
            ^ (schedule[i - 15U] >> 3U) };
        const std::uint32_t s1 { rotr32(schedule[i - 2U], 17U) ^ rotr32(schedule[i - 2U], 19U)
            ^ (schedule[i - 2U] >> 10U) };
        schedule[i] = addMod32(addMod32(schedule[i - 16U], s0), addMod32(schedule[i - 7U], s1));
    }

    std::array<std::uint32_t, 8U> w { state };
    for (std::size_t i { 0U }; i < 64U; ++i) {
        const std::uint32_t sigma1 { rotr32(w[4], 6U) ^ rotr32(w[4], 11U) ^ rotr32(w[4], 25U) };
        const std::uint32_t choose { (w[4] & w[5]) ^ ((~w[4]) & w[6]) };
        const std::uint32_t temp1 { addMod32(
            addMod32(w[7], sigma1), addMod32(choose, addMod32(kRoundConstants[i], schedule[i]))) };
        const std::uint32_t sigma0 { rotr32(w[0], 2U) ^ rotr32(w[0], 13U) ^ rotr32(w[0], 22U) };
        const std::uint32_t majority { (w[0] & w[1]) ^ (w[0] & w[2]) ^ (w[1] & w[2]) };
        const std::uint32_t temp2 { addMod32(sigma0, majority) };
        w[7] = w[6];
        w[6] = w[5];
        w[5] = w[4];
        w[4] = addMod32(w[3], temp1);
        w[3] = w[2];
        w[2] = w[1];
        w[1] = w[0];
        w[0] = addMod32(temp1, temp2);
    }
    for (std::size_t i { 0U }; i < 8U; ++i) {
        state[i] = addMod32(state[i], w[i]);
    }
}

/// @brief Format an 8-word digest state as 64 lowercase hexadecimal digits.
/// @param[in] state Final digest words.
/// @return Lowercase hexadecimal string.
/// @satisfies VICTORIOS-LINEEDIT-002
[[nodiscard]] std::string formatHexDigest(const std::array<std::uint32_t, 8U>& state)
{
    static constexpr char kHex[] { "0123456789abcdef" };
    std::string out;
    out.reserve(kSha256HexLength);
    for (const std::uint32_t word : state) {
        for (std::size_t shiftIndex { 0U }; shiftIndex < 8U; ++shiftIndex) {
            const std::uint32_t shift { static_cast<std::uint32_t>((7U - shiftIndex) * 4U) };
            out.push_back(kHex[(word >> shift) & 0x0FU]);
        }
    }
    return out;
}

} // namespace

/// @satisfies VICTORIOS-LINEEDIT-002
std::string sha256Hex(std::string_view data)
{
    std::array<std::uint32_t, 8U> state {
        0x6a09e667U,
        0xbb67ae85U,
        0x3c6ef372U,
        0xa54ff53aU,
        0x510e527fU,
        0x9b05688cU,
        0x1f83d9abU,
        0x5be0cd19U,
    };

    std::size_t offset { 0U };
    std::array<std::uint8_t, 64U> block {};
    while (offset + 64U <= data.size()) {
        for (std::size_t i { 0U }; i < 64U; ++i) {
            block[i] = static_cast<std::uint8_t>(data[offset + i]);
        }
        compressBlock(state, block.data());
        offset += 64U;
    }

    block.fill(0U);
    const std::size_t rem { data.size() - offset };
    for (std::size_t i { 0U }; i < rem; ++i) {
        block[i] = static_cast<std::uint8_t>(data[offset + i]);
    }
    block[rem] = 0x80U;
    if (rem >= 56U) {
        compressBlock(state, block.data());
        block.fill(0U);
    }

    const std::uint64_t bitLen { static_cast<std::uint64_t>(data.size()) * 8ULL };
    for (std::size_t i { 0U }; i < 8U; ++i) {
        const std::uint64_t shift { static_cast<std::uint64_t>((7U - i) * 8U) };
        block[56U + i] = static_cast<std::uint8_t>((bitLen >> shift) & 0xFFULL);
    }
    compressBlock(state, block.data());
    return formatHexDigest(state);
}

/// @satisfies VICTORIOS-LINEEDIT-002
std::expected<std::string, std::string> sha256FileHex(std::string_view path)
{
    const std::string pathStr { path };
    std::ifstream file(pathStr, std::ios::binary | std::ios::ate);
    if (!file.is_open()) {
        return std::unexpected("failed to open file for SHA-256 hashing: " + pathStr);
    }
    const std::streamoff size { file.tellg() };
    if ((size < 0) || (static_cast<std::size_t>(size) > kSha256MaxFileBytes)) {
        return std::unexpected("file size out of bounds for SHA-256 hashing: " + pathStr);
    }
    file.seekg(0, std::ios::beg);
    std::string buffer(static_cast<std::size_t>(size), '\0');
    if (size > 0) {
        file.read(buffer.data(), size);
        if (!file) {
            return std::unexpected("failed to read file for SHA-256 hashing: " + pathStr);
        }
    }
    return sha256Hex(buffer);
}

} // namespace lineedit
