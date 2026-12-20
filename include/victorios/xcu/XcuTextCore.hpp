#pragma once

#include <stddef.h>
#include <stdint.h>

namespace victorios::xcu {

/// @brief Maximum bytes scanned by bounded text filter helpers.
constexpr size_t kMaxTextUtilScan = 256U;

/// @brief One 1-based inclusive range parsed for `cut`.
struct CutRange {
    /// @brief Starting 1-based field or byte index.
    size_t start;
    /// @brief Ending 1-based index, or zero for open-ended ranges.
    size_t end;
};

/// @brief Update the IEEE Std 1003.1 `cksum` 32-bit checksum state.
/// @param crc Running checksum accumulator initialized to zero.
/// @param data Input byte slice.
/// @param len Number of bytes in `data`.
/// @return Updated checksum accumulator.
inline uint32_t updatePosixCrc32(uint32_t crc, const uint8_t* data, size_t len) noexcept
{
    if (data == nullptr || len == 0U)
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

/// @brief Finalize the IEEE Std 1003.1 `cksum` 32-bit checksum with input length.
/// @param crc Running checksum accumulator from `updatePosixCrc32`.
/// @param totalLen Total processed input byte count.
/// @return Final complemented 32-bit checksum value.
inline uint32_t finalizePosixCrc32(uint32_t crc, uint64_t totalLen) noexcept
{
    uint64_t remaining = totalLen;
    uint8_t lenBytes[8] { };
    size_t count = 0U;
    while (remaining > 0U && count < sizeof(lenBytes)) {
        lenBytes[count++] = static_cast<uint8_t>(remaining & 0xFFU);
        remaining >>= 8U;
    }
    if (count > 0U)
        crc = updatePosixCrc32(crc, lenBytes, count);
    return ~crc;
}

/// @brief Parse a comma-separated list of 1-based `cut` ranges.
/// @param spec Null-terminated range specification string.
/// @param out Output range array.
/// @param maxRanges Capacity of `out`.
/// @return Number of parsed ranges, or zero when invalid.
inline size_t parseCutRanges(const char* spec, CutRange* out, size_t maxRanges) noexcept
{
    if (spec == nullptr || spec[0] == '\0' || out == nullptr || maxRanges == 0U)
        return 0U;

    size_t i = 0U;
    size_t count = 0U;
    while (i < kMaxTextUtilScan && count < maxRanges) {
        size_t start = 0U;
        size_t end = 0U;
        bool sawStart = false;
        bool sawDash = false;
        bool sawEnd = false;

        while (i < kMaxTextUtilScan && spec[i] >= '0' && spec[i] <= '9') {
            sawStart = true;
            start = start * 10U + static_cast<size_t>(spec[i] - '0');
            if (start > 65535U)
                return 0U;
            ++i;
        }
        if (i < kMaxTextUtilScan && spec[i] == '-') {
            sawDash = true;
            ++i;
            while (i < kMaxTextUtilScan && spec[i] >= '0' && spec[i] <= '9') {
                sawEnd = true;
                end = end * 10U + static_cast<size_t>(spec[i] - '0');
                if (end > 65535U)
                    return 0U;
                ++i;
            }
        }
        if (!sawStart && !sawDash)
            return 0U;
        if (sawDash && !sawStart && !sawEnd)
            return 0U;
        if (!sawDash) {
            if (start == 0U)
                return 0U;
            end = start;
        } else if (!sawStart) {
            if (end == 0U)
                return 0U;
            start = 1U;
        } else if (sawEnd) {
            if (start == 0U || end < start)
                return 0U;
        } else {
            if (start == 0U)
                return 0U;
            end = 0U;
        }

        out[count++] = CutRange { start, end };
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
inline size_t expandTrSet(const char* spec, uint8_t* out, size_t maxOut) noexcept
{
    if (spec == nullptr || out == nullptr || maxOut == 0U)
        return 0U;

    size_t i = 0U;
    size_t count = 0U;
    auto readOne = [&](uint8_t& ch) noexcept -> bool {
        if (i >= kMaxTextUtilScan || spec[i] == '\0')
            return false;
        if (spec[i] == '\\' && i + 1U < kMaxTextUtilScan && spec[i + 1U] != '\0') {
            ++i;
            switch (spec[i]) {
            case 'n':
                ch = '\n';
                break;
            case 't':
                ch = '\t';
                break;
            case 'r':
                ch = '\r';
                break;
            case '\\':
                ch = '\\';
                break;
            case '0':
            case '1':
            case '2':
            case '3':
            case '4':
            case '5':
            case '6':
            case '7': {
                uint32_t v = static_cast<uint32_t>(spec[i] - '0');
                for (size_t k = 0U; k < 2U && i + 1U < kMaxTextUtilScan
                    && spec[i + 1U] >= '0' && spec[i + 1U] <= '7';
                    ++k) {
                    v = (v << 3U) | static_cast<uint32_t>(spec[++i] - '0');
                }
                ch = static_cast<uint8_t>(v & 0xFFU);
                break;
            }
            default:
                ch = static_cast<uint8_t>(spec[i]);
                break;
            }
            ++i;
            return true;
        }
        ch = static_cast<uint8_t>(spec[i++]);
        return true;
    };

    auto matchClass = [&](const char* name, size_t nameLen) noexcept -> bool {
        if (i + nameLen > kMaxTextUtilScan)
            return false;
        for (size_t k = 0U; k < nameLen; ++k) {
            if (spec[i + k] != name[k])
                return false;
        }
        i += nameLen;
        return true;
    };

    while (i < kMaxTextUtilScan && spec[i] != '\0' && count < maxOut) {
        if (matchClass("[:lower:]", 9U)) {
            for (uint8_t c = 'a'; c <= 'z' && count < maxOut; ++c)
                out[count++] = c;
            continue;
        }
        if (matchClass("[:upper:]", 9U)) {
            for (uint8_t c = 'A'; c <= 'Z' && count < maxOut; ++c)
                out[count++] = c;
            continue;
        }
        if (matchClass("[:digit:]", 9U)) {
            for (uint8_t c = '0'; c <= '9' && count < maxOut; ++c)
                out[count++] = c;
            continue;
        }
        if (matchClass("[:space:]", 9U)) {
            static constexpr uint8_t kSpaces[] = { ' ', '\t', '\n', '\r', '\v', '\f' };
            for (size_t k = 0U; k < sizeof(kSpaces) && count < maxOut; ++k)
                out[count++] = kSpaces[k];
            continue;
        }

        uint8_t first = 0U;
        if (!readOne(first))
            break;
        if (i + 1U < kMaxTextUtilScan && spec[i] == '-' && spec[i + 1U] != '\0') {
            ++i;
            uint8_t last = 0U;
            if (readOne(last) && first <= last) {
                for (uint32_t c = first; c <= last && count < maxOut; ++c)
                    out[count++] = static_cast<uint8_t>(c);
                continue;
            }
            if (count < maxOut)
                out[count++] = first;
            if (count < maxOut)
                out[count++] = '-';
            if (count < maxOut)
                out[count++] = last;
            continue;
        }
        out[count++] = first;
    }
    return count;
}

/// @brief Compute the break offset for one line in the `fold` utility.
/// @param line Input line slice.
/// @param len Length of `line` in bytes.
/// @param width Maximum output column width.
/// @param breakSpaces True to prefer breaking at the last blank within `width`.
/// @return Number of bytes to emit before inserting a newline.
inline size_t computeFoldBreak(const char* line, size_t len, size_t width, bool breakSpaces) noexcept
{
    if (line == nullptr || len == 0U || width == 0U)
        return 0U;
    if (len <= width)
        return len;
    if (breakSpaces) {
        size_t pos = width;
        while (pos > 0U) {
            const char ch = line[pos - 1U];
            if (ch == ' ' || ch == '\t')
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
inline size_t expandTabsLine(const char* src, size_t srcLen, size_t tabStop, char* dst, size_t dstCap) noexcept
{
    if (dst == nullptr || dstCap == 0U)
        return 0U;
    if (src == nullptr || tabStop == 0U) {
        dst[0] = '\0';
        return 0U;
    }

    const size_t limit = srcLen < kMaxTextUtilScan ? srcLen : kMaxTextUtilScan;
    const size_t maxOut = dstCap - 1U;
    size_t out = 0U;
    size_t col = 0U;

    for (size_t i = 0U; i < limit && out < maxOut; ++i) {
        if (src[i] == '\t') {
            const size_t spaces = tabStop - (col % tabStop);
            for (size_t s = 0U; s < spaces && out < maxOut; ++s) {
                dst[out++] = ' ';
                ++col;
            }
        } else {
            dst[out++] = src[i];
            col = (src[i] == '\n') ? 0U : (col + 1U);
        }
    }
    dst[out] = '\0';
    return out;
}

} // namespace victorios::xcu
