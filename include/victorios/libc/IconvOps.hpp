#pragma once

#include "victorios/libc/StringOps.hpp"

#include <stddef.h>
#include <stdint.h>

/// @brief Freestanding character-conversion cores backing `iconv.h`.
namespace victorios::libc {

/// @brief Supported conversion descriptor kinds.
enum class IconvKind : uint8_t {
    /// @brief UTF-8 to UTF-8 passthrough.
    Utf8 = 0U,
    /// @brief ASCII filter rejecting bytes above `0x7F`.
    Ascii = 1U,
    /// @brief UTF-8 to ISO-8859-1 (Latin-1) down-conversion.
    Utf8ToLatin1 = 2U,
    /// @brief ISO-8859-1 (Latin-1) to UTF-8 up-conversion.
    Latin1ToUtf8 = 3U,
    /// @brief Byte-for-byte passthrough (Latin-1 to Latin-1).
    Passthrough = 4U,
    /// @brief Unknown or unsupported codeset pair.
    Unsupported = 255U
};

/// @brief Decode one UTF-8 sequence.
/// @param s Input bytes.
/// @param avail Available input bytes.
/// @param cp Output code point.
/// @param used Output consumed byte count.
/// @return True when a valid sequence was decoded.
inline bool utf8Decode(const uint8_t* s, size_t avail, uint32_t& cp, size_t& used) noexcept
{
    if (s == nullptr || avail == 0U)
        return false;
    const uint8_t b0 = s[0];
    if (b0 < 0x80U) {
        cp = b0;
        used = 1U;
        return true;
    }
    size_t len = 0U;
    uint32_t val = 0U;
    if ((b0 & 0xE0U) == 0xC0U) {
        len = 2U;
        val = b0 & 0x1FU;
    } else if ((b0 & 0xF0U) == 0xE0U) {
        len = 3U;
        val = b0 & 0x0FU;
    } else if ((b0 & 0xF8U) == 0xF0U) {
        len = 4U;
        val = b0 & 0x07U;
    } else {
        return false;
    }
    if (avail < len)
        return false;
    for (size_t i = 1U; i < len; ++i) {
        if ((s[i] & 0xC0U) != 0x80U)
            return false;
        val = (val << 6U) | (s[i] & 0x3FU);
    }
    cp = val;
    used = len;
    return true;
}

/// @brief Encode one code point as UTF-8.
/// @param out Output buffer.
/// @param outCap Output capacity.
/// @param cp Code point.
/// @return Bytes written, or zero on invalid code point or overflow.
inline size_t utf8Encode(uint8_t* out, size_t outCap, uint32_t cp) noexcept
{
    if (out == nullptr || outCap == 0U)
        return 0U;
    if (cp < 0x80U) {
        out[0] = static_cast<uint8_t>(cp);
        return 1U;
    }
    if (cp < 0x800U) {
        if (outCap < 2U)
            return 0U;
        out[0] = static_cast<uint8_t>(0xC0U | (cp >> 6U));
        out[1] = static_cast<uint8_t>(0x80U | (cp & 0x3FU));
        return 2U;
    }
    if (cp < 0x10000U) {
        if (outCap < 3U)
            return 0U;
        out[0] = static_cast<uint8_t>(0xE0U | (cp >> 12U));
        out[1] = static_cast<uint8_t>(0x80U | ((cp >> 6U) & 0x3FU));
        out[2] = static_cast<uint8_t>(0x80U | (cp & 0x3FU));
        return 3U;
    }
    if (cp < 0x110000U) {
        if (outCap < 4U)
            return 0U;
        out[0] = static_cast<uint8_t>(0xF0U | (cp >> 18U));
        out[1] = static_cast<uint8_t>(0x80U | ((cp >> 12U) & 0x3FU));
        out[2] = static_cast<uint8_t>(0x80U | ((cp >> 6U) & 0x3FU));
        out[3] = static_cast<uint8_t>(0x80U | (cp & 0x3FU));
        return 4U;
    }
    return 0U;
}

/// @brief Convert bytes between supported codesets.
/// @param kind Conversion kind from iconvPair-style classification.
/// @param in Input buffer.
/// @param inLen Input byte count.
/// @param out Output buffer.
/// @param outCap Output capacity.
/// @param outLen Output produced byte count.
/// @return 0 on success, 1 on invalid input (EILSEQ), 2 on output overflow (E2BIG).
inline int iconvConvert(IconvKind kind, const uint8_t* in, size_t inLen, uint8_t* out,
    size_t outCap, size_t& outLen) noexcept
{
    outLen = 0U;
    if (in == nullptr || out == nullptr)
        return 1;
    size_t ip = 0U;
    while (ip < inLen) {
        uint32_t cp = 0U;
        size_t used = 0U;
        switch (kind) {
        case IconvKind::Utf8:
            if (!utf8Decode(in + ip, inLen - ip, cp, used))
                return 1;
            if (outLen + used > outCap)
                return 2;
            for (size_t i = 0U; i < used; ++i)
                out[outLen + i] = in[ip + i];
            outLen += used;
            ip += used;
            break;
        case IconvKind::Ascii:
            if (in[ip] > 0x7FU)
                return 1;
            if (outLen + 1U > outCap)
                return 2;
            out[outLen++] = in[ip++];
            break;
        case IconvKind::Utf8ToLatin1:
            if (!utf8Decode(in + ip, inLen - ip, cp, used))
                return 1;
            if (cp > 0xFFU)
                return 1;
            if (outLen + 1U > outCap)
                return 2;
            out[outLen++] = static_cast<uint8_t>(cp);
            ip += used;
            break;
        case IconvKind::Latin1ToUtf8: {
            const uint32_t b = in[ip];
            const size_t enc = utf8Encode(out + outLen, outCap - outLen, b);
            if (enc == 0U)
                return outLen + 1U > outCap ? 2 : 1;
            outLen += enc;
            ++ip;
            break;
        }
        case IconvKind::Passthrough:
            if (outLen + 1U > outCap)
                return 2;
            out[outLen++] = in[ip++];
            break;
        default:
            return 1;
        }
    }
    return 0;
}

/// @brief Classify an ordered codeset pair into a conversion kind.
/// @param from Source codeset name.
/// @param to Destination codeset name.
/// @return Conversion kind, or `IconvKind::Unsupported` when not supported.
inline IconvKind iconvPairKind(const char* from, const char* to) noexcept
{
    auto eq = [](const char* a, const char* b) noexcept -> bool {
        if (a == nullptr || b == nullptr)
            return false;
        while (*a != '\0' && *b != '\0') {
            char ca = *a;
            char cb = *b;
            if (ca >= 'A' && ca <= 'Z')
                ca = static_cast<char>(ca - 'A' + 'a');
            if (cb >= 'A' && cb <= 'Z')
                cb = static_cast<char>(cb - 'A' + 'a');
            if (ca != cb)
                return false;
            ++a;
            ++b;
        }
        return *a == *b;
    };
    const bool f8 = eq(from, "utf-8") || eq(from, "utf8");
    const bool t8 = eq(to, "utf-8") || eq(to, "utf8");
    const bool fa = eq(from, "ascii") || eq(from, "us-ascii");
    const bool ta = eq(to, "ascii") || eq(to, "us-ascii");
    (void)fa;
    const bool f1 = eq(from, "iso-8859-1") || eq(from, "latin1") || eq(from, "iso8859-1");
    const bool t1 = eq(to, "iso-8859-1") || eq(to, "latin1") || eq(to, "iso8859-1");
    if (f8 && t8)
        return IconvKind::Utf8;
    if (f8 && ta)
        return IconvKind::Ascii;
    if (f8 && t1)
        return IconvKind::Utf8ToLatin1;
    if (f1 && t8)
        return IconvKind::Latin1ToUtf8;
    if (f1 && t1)
        return IconvKind::Passthrough;
    return IconvKind::Unsupported;
}

} // namespace victorios::libc
