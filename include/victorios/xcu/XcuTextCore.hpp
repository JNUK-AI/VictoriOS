#pragma once

#include <stddef.h>
#include <stdint.h>

namespace victorios::xcu {

/// @brief Maximum bytes scanned by bounded text filter helpers.
constexpr size_t kMaxTextUtilScan = 256U;

/// @brief One 1-based inclusive range parsed for `cut`.
/// @satisfies POSIX-2024-XCU-CKSUM
struct CutRange {
    /// @brief Starting 1-based field or byte index.
    size_t start;
    /// @brief Ending 1-based index, or zero for open-ended ranges.
    size_t end;
};

/// @brief Update the IEEE Std 1003.1 `cksum` 32-bit checksum state.
/// @param crc Running checksum accumulator initialised to zero.
/// @param data Input byte slice.
/// @param len Number of bytes in `data`.
/// @return Updated checksum accumulator.
/// @satisfies POSIX-2024-XCU-CKSUM
inline uint32_t updatePosixCrc32(uint32_t crc, const uint8_t* data, size_t len) noexcept
{
    if ((data == nullptr) || (len == 0U))
        return crc;
    const size_t limit = len < kMaxTextUtilScan ? len : kMaxTextUtilScan;
    for (size_t i = 0U; i < limit; ++i) {
        crc ^= static_cast<uint32_t>(data[i]) << 24U;
        for (uint32_t bit = 0U; bit < 8U; ++bit) {
            if ((crc & 0x80000000U) != 0U)
                crc = (crc << 1U) ^ 0x04C11DB7U;
            else
                crc <<= 1U;
        }
    }
    return crc;
}

/// @brief Finalise the IEEE Std 1003.1 `cksum` 32-bit checksum with input length.
/// @param crc Running checksum accumulator from `updatePosixCrc32`.
/// @param totalLen Total processed input byte count.
/// @return Final complemented 32-bit checksum value.
/// @satisfies POSIX-2024-XCU-CKSUM
inline uint32_t finalizePosixCrc32(uint32_t crc, uint64_t totalLen) noexcept
{
    uint64_t remaining = totalLen;
    uint8_t lenBytes[8] {};
    size_t count = 0U;
    while ((remaining > 0U) && (count < sizeof(lenBytes))) {
        lenBytes[count++] = static_cast<uint8_t>(remaining & 0xFFU);
        remaining >>= 8U;
    }
    if (count > 0U)
        crc = updatePosixCrc32(crc, lenBytes, count);
    return ~crc;
}

/// @brief Internal helper routines for bounded text filter parsers.
namespace detail {

/// @brief Parse a bounded 16-bit unsigned decimal number in a `cut` specification.
/// @param spec Range specification string.
/// @param pos Current scan offset updated past digits.
/// @param outVal Parsed numeric value.
/// @param sawDigits True when at least one digit was parsed.
/// @return False only when the value exceeds `65535U`.
/// @satisfies POSIX-2024-XCU-CKSUM
inline bool parseCutUint(const char* spec, size_t& pos, size_t& outVal, bool& sawDigits) noexcept
{
    outVal    = 0U;
    sawDigits = false;
    while ((pos < kMaxTextUtilScan) && (spec[pos] >= '0') && (spec[pos] <= '9')) {
        sawDigits = true;
        outVal    = outVal * 10U + static_cast<size_t>(spec[pos] - '0');
        if (outVal > 65535U)
            return false;
        ++pos;
    }
    return true;
}

/// @brief Validate and normalise parsed `cut` range endpoints.
/// @param sawStart True when a start endpoint appeared before `-`.
/// @param sawDash True when a range dash `-` appeared.
/// @param sawEnd True when an end endpoint appeared after `-`.
/// @param range Range descriptor validated and normalised in place.
/// @return True when the endpoint combination is valid.
/// @satisfies POSIX-2024-XCU-CKSUM
inline bool normaliseCutRange(bool sawStart, bool sawDash, bool sawEnd, CutRange& range) noexcept
{
    if (!sawDash) {
        if (!sawStart || (range.start == 0U))
            return false;
        range.end = range.start;
        return true;
    }
    if (!sawStart && !sawEnd)
        return false;
    if (!sawStart) {
        if (range.end == 0U)
            return false;
        range.start = 1U;
        return true;
    }
    if (range.start == 0U)
        return false;
    if (sawEnd)
        return range.end >= range.start;
    range.end = 0U;
    return true;
}

/// @brief Parse one single `cut` range element at `pos`.
/// @param spec Range specification string.
/// @param pos Current scan offset updated past the range.
/// @param outRange Parsed and normalised range written on success.
/// @return True when a valid range element was parsed.
/// @satisfies POSIX-2024-XCU-CKSUM
inline bool parseOneCutRange(const char* spec, size_t& pos, CutRange& outRange) noexcept
{
    outRange      = CutRange { 0U, 0U };
    bool sawStart = false;
    bool sawDash  = false;
    bool sawEnd   = false;
    if (!parseCutUint(spec, pos, outRange.start, sawStart))
        return false;
    if ((pos < kMaxTextUtilScan) && (spec[pos] == '-')) {
        sawDash = true;
        ++pos;
        if (!parseCutUint(spec, pos, outRange.end, sawEnd))
            return false;
    }
    return normaliseCutRange(sawStart, sawDash, sawEnd, outRange);
}

/// @brief Decode up to three octal digits in a `tr` escape sequence.
/// @param spec Character set specification string.
/// @param pos Current offset pointing at the first octal digit.
/// @return Decoded 8-bit byte value.
/// @satisfies POSIX-2024-XCU-CKSUM
inline uint8_t readTrOctal(const char* spec, size_t& pos) noexcept
{
    uint32_t v = static_cast<uint32_t>(spec[pos] - '0');
    for (size_t k = 0U; (k < 2U) && (pos + 1U < kMaxTextUtilScan); ++k) {
        const char next = spec[pos + 1U];
        if ((next < '0') || (next > '7'))
            break;
        ++pos;
        v = (v << 3U) | static_cast<uint32_t>(next - '0');
    }
    return static_cast<uint8_t>(v & 0xFFU);
}

/// @brief Decode one backslash escape in a `tr` specification.
/// @param spec Character set specification string.
/// @param pos Offset pointing at the escaped byte, updated past it.
/// @return Decoded 8-bit byte value.
/// @satisfies POSIX-2024-XCU-CKSUM
inline uint8_t readTrEscape(const char* spec, size_t& pos) noexcept
{
    const char code = spec[pos];
    uint8_t ch      = static_cast<uint8_t>(code);
    if (code == 'n')
        ch = static_cast<unsigned char>('\n');
    else if (code == 't')
        ch = static_cast<unsigned char>('\t');
    else if (code == 'r')
        ch = static_cast<unsigned char>('\r');
    else if (code == '\\')
        ch = static_cast<unsigned char>('\\');
    else if ((code >= '0') && (code <= '7'))
        ch = readTrOctal(spec, pos);
    ++pos;
    return ch;
}

/// @brief Read one literal or escaped byte from a `tr` specification.
/// @param spec Character set specification string.
/// @param pos Current scan offset updated past the byte.
/// @param ch Output decoded byte.
/// @return True when a byte was read.
/// @satisfies POSIX-2024-XCU-CKSUM
inline bool readTrByte(const char* spec, size_t& pos, uint8_t& ch) noexcept
{
    if ((pos >= kMaxTextUtilScan) || (spec[pos] == '\0'))
        return false;
    if ((spec[pos] == '\\') && (pos + 1U < kMaxTextUtilScan) && (spec[pos + 1U] != '\0')) {
        ++pos;
        ch = readTrEscape(spec, pos);
        return true;
    }
    // else: intentionally unhandled
    ch = static_cast<uint8_t>(spec[pos++]);
    return true;
}

/// @brief Match a named `tr` character class literal at `pos`.
/// @param spec Character set specification string.
/// @param pos Current scan offset advanced past `name` on match.
/// @param name Literal class string such as `"[:lower:]"`.
/// @param nameLen Byte length of `name`.
/// @return True when `name` matches at `pos`.
/// @satisfies POSIX-2024-XCU-CKSUM
// misra-cpp23-exempt: MISRA-M23-020 (constexpr-cpp23) - mutates pos through pointer, reference, or compound operator
inline bool matchTrClass(const char* spec, size_t& pos, const char* name, size_t nameLen) noexcept
{
    if (pos + nameLen > kMaxTextUtilScan)
        return false;
    for (size_t k = 0U; k < nameLen; ++k) {
        if (spec[pos + k] != name[k])
            return false;
    }
    pos += nameLen;
    return true;
}

/// @brief Mutable output buffer for `tr` character set expansion.
/// @satisfies POSIX-2024-XCU-CMP
struct TrOutBuf {
    /// @brief Destination byte array.
    uint8_t* data;
    /// @brief Capacity of `data`.
    size_t maxOut;
    /// @brief Number of bytes written so far.
    size_t count;
};

/// @brief Append an inclusive byte range `[first, last]` to a `tr` output buffer.
/// @param first Starting byte value.
/// @param last Ending byte value.
/// @param buf Output buffer state updated in place.
/// @satisfies POSIX-2024-XCU-CMP
inline void emitTrRange(uint8_t first, uint8_t last, TrOutBuf& buf) noexcept
{
    for (uint32_t c = first; (c <= last) && (buf.count < buf.maxOut); ++c)
        buf.data[buf.count++] = static_cast<uint8_t>(c);
}

/// @brief Expand a named POSIX `tr` character class at `pos` when present.
/// @param spec Character set specification string.
/// @param pos Current scan offset advanced past the class on match.
/// @param buf Output buffer state updated in place.
/// @return True when a character class was matched and expanded.
/// @satisfies POSIX-2024-XCU-CMP
inline bool tryExpandTrClass(const char* spec, size_t& pos, TrOutBuf& buf) noexcept
{
    if (matchTrClass(spec, pos, "[:lower:]", 9U)) {
        emitTrRange(static_cast<unsigned char>('a'), static_cast<unsigned char>('z'), buf);
        return true;
    }
    if (matchTrClass(spec, pos, "[:upper:]", 9U)) {
        emitTrRange(static_cast<unsigned char>('A'), static_cast<unsigned char>('Z'), buf);
        return true;
    }
    if (matchTrClass(spec, pos, "[:digit:]", 9U)) {
        emitTrRange(static_cast<unsigned char>('0'), static_cast<unsigned char>('9'), buf);
        return true;
    }
    if (matchTrClass(spec, pos, "[:space:]", 9U)) {
        static constexpr uint8_t kSpaces[] = { ' ', '\t', '\n', '\r', '\v', '\f' };
        for (size_t k = 0U; (k < sizeof(kSpaces)) && (buf.count < buf.maxOut); ++k)
            buf.data[buf.count++] = kSpaces[k];
        return true;
    }
    return false;
}

/// @brief Expand a `first-last` range or fallback literal bytes into `buf`.
/// @param first Leading byte before `-`.
/// @param spec Character set specification string.
/// @param pos Offset right after `-`, updated past the endpoint byte.
/// @param buf Output buffer state updated in place.
/// @satisfies POSIX-2024-XCU-CMP
inline void expandTrDashRange(uint8_t first, const char* spec, size_t& pos, TrOutBuf& buf) noexcept
{
    uint8_t last = 0U;
    if (readTrByte(spec, pos, last) && (first <= last)) {
        emitTrRange(first, last, buf);
        return;
    }
    if (buf.count < buf.maxOut)
        buf.data[buf.count++] = first;
    if (buf.count < buf.maxOut)
        buf.data[buf.count++] = static_cast<unsigned char>('-');
    if (buf.count < buf.maxOut)
        buf.data[buf.count++] = last;
}

} // namespace detail

/// @brief Parse a comma-separated list of 1-based `cut` ranges.
/// @param spec Null-terminated range specification string.
/// @param out Output range array.
/// @param maxRanges Capacity of `out`.
/// @return Number of parsed ranges, or zero when invalid.
/// @satisfies POSIX-2024-XCU-CMP
inline size_t parseCutRanges(const char* spec, CutRange* out, size_t maxRanges) noexcept
{
    if ((spec == nullptr) || (spec[0] == '\0') || (out == nullptr) || (maxRanges == 0U))
        return 0U;

    size_t i     = 0U;
    size_t count = 0U;
    while ((i < kMaxTextUtilScan) && (count < maxRanges)) {
        CutRange range {};
        if (!detail::parseOneCutRange(spec, i, range))
            return 0U;
        out[count++] = range;
        if (i >= kMaxTextUtilScan)
            break;
        if (spec[i] == '\0')
            return count;
        if (spec[i] != ',')
            return 0U;
        ++i;
    }
    return 0U;
}

/// @brief Expand a `tr` character set specification into concrete byte values.
/// @param spec Null-terminated set specification string.
/// @param out Output byte array.
/// @param maxOut Capacity of `out`.
/// @return Number of bytes written into `out`.
/// @satisfies POSIX-2024-XCU-CMP
// misra-cpp23-exempt: MISRA-M23-020 (constexpr-cpp23) - mutates out through pointer, reference, or compound operator
inline size_t expandTrSet(const char* spec, uint8_t* out, size_t maxOut) noexcept
{
    if ((spec == nullptr) || (out == nullptr) || (maxOut == 0U))
        return 0U;

    size_t i = 0U;
    detail::TrOutBuf buf { out, maxOut, 0U };
    while ((i < kMaxTextUtilScan) && (spec[i] != '\0') && (buf.count < buf.maxOut)) {
        if (detail::tryExpandTrClass(spec, i, buf))
            continue;

        uint8_t first = 0U;
        if (!detail::readTrByte(spec, i, first))
            break;
        if ((i + 1U < kMaxTextUtilScan) && (spec[i] == '-') && (spec[i + 1U] != '\0')) {
            ++i;
            detail::expandTrDashRange(first, spec, i, buf);
            continue;
        }
        buf.data[buf.count++] = first;
    }
    return buf.count;
}

/// @brief Compute the break offset for one line in the `fold` utility.
/// @param line Input line slice.
/// @param len Length of `line` in bytes.
/// @param width Maximum output column width.
/// @param breakSpaces True to prefer breaking at the last blank within `width`.
/// @return Number of bytes to emit before inserting a newline.
/// @satisfies POSIX-2024-XCU-CMP
inline size_t computeFoldBreak(const char* line, size_t len, size_t width, bool breakSpaces) noexcept
{
    if ((line == nullptr) || (len == 0U) || (width == 0U))
        return 0U;
    if (len <= width)
        return len;
    if (breakSpaces) {
        size_t pos = width;
        while (pos > 0U) {
            const char ch = line[pos - 1U];
            if ((ch == ' ') || (ch == '\t'))
                return pos;
            --pos;
        }
    }
    return width;
}

/// @brief Expand horizontal tabs into spaces for the `expand` utility.
/// @param src Input line slice.
/// @param srcLen Length of `src` in bytes.
/// @param tabStop Column spacing between tab stops.
/// @param dst Output buffer for expanded bytes.
/// @param dstCap Capacity of `dst` in bytes.
/// @return Number of bytes written excluding the null terminator.
/// @satisfies POSIX-2024-XCU-CMP
inline size_t expandTabsLine(const char* src, size_t srcLen, size_t tabStop, char* dst, size_t dstCap) noexcept
{
    if ((dst == nullptr) || (dstCap == 0U))
        return 0U;
    if ((src == nullptr) || (tabStop == 0U)) {
        dst[0] = '\0';
        return 0U;
    }

    const size_t limit  = srcLen < kMaxTextUtilScan ? srcLen : kMaxTextUtilScan;
    const size_t maxOut = dstCap - 1U;
    size_t out          = 0U;
    size_t col          = 0U;

    for (size_t i = 0U; (i < limit) && (out < maxOut); ++i) {
        if (src[i] == '\t') {
            const size_t spaces = tabStop - (col % tabStop);
            for (size_t s = 0U; (s < spaces) && (out < maxOut); ++s) {
                dst[out++] = ' ';
                ++col;
            }
        } else {
            dst[out++] = src[i];
            col        = (src[i] == '\n') ? 0U : (col + 1U);
        }
    }
    dst[out] = '\0';
    return out;
}

} // namespace victorios::xcu
