#pragma once

#include "victorios/libc/StringOps.hpp"

#include <stddef.h>
#include <stdint.h>

/// @brief Freestanding character-conversion cores backing `iconv.h`.
namespace victorios::libc {

/// @brief Supported conversion descriptor kinds.
/// @satisfies POSIX-2024-STR-001-02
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
/// @satisfies POSIX-2024-STR-001-02
inline bool utf8Decode(const uint8_t* s, size_t avail, uint32_t& cp, size_t& used) noexcept
{
    if ((s == nullptr) || (avail == 0U))
        return false;
    const uint8_t b0 = s[0];
    if (b0 < 0x80U) {
        cp   = b0;
        used = 1U;
        return true;
    }
    size_t len   = 0U;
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
    cp   = val;
    used = len;
    return true;
}

/// @brief Encode one code point as UTF-8.
/// @param out Output buffer.
/// @param outCap Output capacity.
/// @param cp Code point.
/// @return Bytes written, or zero on invalid code point or overflow.
/// @satisfies POSIX-2024-STR-001-02
inline size_t utf8Encode(uint8_t* out, size_t outCap, uint32_t cp) noexcept
{
    if ((out == nullptr) || (outCap == 0U))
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

/// @brief Parameters for one codeset conversion call.
/// @satisfies POSIX-2024-STR-001-02
struct IconvRequest {
    /// @brief Conversion kind from codeset pair classification.
    IconvKind kind { IconvKind::Unsupported };
    /// @brief Input byte buffer.
    const uint8_t* in { nullptr };
    /// @brief Input byte count.
    size_t inLen { 0U };
    /// @brief Output byte buffer.
    uint8_t* out { nullptr };
    /// @brief Output buffer capacity in bytes.
    size_t outCap { 0U };
};

/// @brief Internal conversion helpers for `IconvOps.hpp`.
namespace detail {

/// @brief Normalised codeset identifier for pair classification.
/// @satisfies POSIX-2024-STR-001-02
enum class CodesetId : uint8_t {
    /// @brief Unknown or unsupported codeset.
    Unknown = 0U,
    /// @brief UTF-8 encoding.
    Utf8 = 1U,
    /// @brief Seven-bit ASCII encoding.
    Ascii = 2U,
    /// @brief ISO-8859-1 Latin-1 encoding.
    Latin1 = 3U
};

/// @brief Compare two ASCII strings without case sensitivity.
/// @param a First string.
/// @param b Second string.
/// @return True when both strings match case-insensitively.
/// @satisfies POSIX-2024-STR-001-02
inline bool iconvEqIgnoreCase(const char* a, const char* b) noexcept
{
    if ((a == nullptr) || (b == nullptr))
        return false;
    while ((*a != '\0') && (*b != '\0')) {
        const char ca = ((*a >= 'A') && (*a <= 'Z')) ? static_cast<char>(*a - 'A' + 'a') : *a;
        const char cb = ((*b >= 'A') && (*b <= 'Z')) ? static_cast<char>(*b - 'A' + 'a') : *b;
        if (ca != cb)
            return false;
        ++a;
        ++b;
    }
    return *a == *b;
}

/// @brief Map a codeset name to a `CodesetId`.
/// @param name Codeset name string.
/// @return Matching `CodesetId`, or `CodesetId::Unknown`.
/// @satisfies POSIX-2024-STR-001-02
inline CodesetId iconvClassifyCodec(const char* name) noexcept
{
    if (iconvEqIgnoreCase(name, "utf-8") || iconvEqIgnoreCase(name, "utf8"))
        return CodesetId::Utf8;
    if (iconvEqIgnoreCase(name, "ascii") || iconvEqIgnoreCase(name, "us-ascii"))
        return CodesetId::Ascii;
    if (iconvEqIgnoreCase(name, "iso-8859-1") || iconvEqIgnoreCase(name, "latin1")
        || iconvEqIgnoreCase(name, "iso8859-1"))
        return CodesetId::Latin1;
    return CodesetId::Unknown;
}

/// @brief Copy one validated UTF-8 sequence from input to output.
/// @param req Conversion request.
/// @param ip Current input offset; advanced on success.
/// @param outLen Current output length; advanced on success.
/// @return Zero on success, 1 on invalid input, or 2 on overflow.
/// @satisfies POSIX-2024-STR-001-02
inline int iconvStepUtf8(const IconvRequest& req, size_t& ip, size_t& outLen) noexcept
{
    uint32_t cp = 0U;
    size_t used = 0U;
    if (!utf8Decode(req.in + ip, req.inLen - ip, cp, used))
        return 1;
    if (outLen + used > req.outCap)
        return 2;
    for (size_t i = 0U; i < used; ++i)
        req.out[outLen + i] = req.in[ip + i];
    outLen += used;
    ip += used;
    return 0;
}

/// @brief Convert one UTF-8 sequence to a single Latin-1 byte.
/// @param req Conversion request.
/// @param ip Current input offset; advanced on success.
/// @param outLen Current output length; advanced on success.
/// @return Zero on success, 1 on invalid input, or 2 on overflow.
/// @satisfies POSIX-2024-STR-001-02
inline int iconvStepUtf8ToLatin1(const IconvRequest& req, size_t& ip, size_t& outLen) noexcept
{
    uint32_t cp = 0U;
    size_t used = 0U;
    if (!utf8Decode(req.in + ip, req.inLen - ip, cp, used) || (cp > 0xFFU))
        return 1;
    if (outLen + 1U > req.outCap)
        return 2;
    req.out[outLen++] = static_cast<uint8_t>(cp);
    ip += used;
    return 0;
}

/// @brief Convert one byte according to `req.kind`.
/// @param req Conversion request.
/// @param ip Current input offset; advanced on success.
/// @param outLen Current output length; advanced on success.
/// @return Zero on success, 1 on invalid input, or 2 on overflow.
/// @satisfies POSIX-2024-STR-001-02
inline int iconvStep(const IconvRequest& req, size_t& ip, size_t& outLen) noexcept
{
    if (req.kind == IconvKind::Utf8)
        return iconvStepUtf8(req, ip, outLen);
    if (req.kind == IconvKind::Utf8ToLatin1)
        return iconvStepUtf8ToLatin1(req, ip, outLen);
    if (req.kind == IconvKind::Ascii) {
        if (req.in[ip] > 0x7FU)
            return 1;
        if (outLen + 1U > req.outCap)
            return 2;
        req.out[outLen++] = req.in[ip++];
        return 0;
    }
    if (req.kind == IconvKind::Latin1ToUtf8) {
        const size_t enc = utf8Encode(req.out + outLen, req.outCap - outLen, req.in[ip]);
        if (enc == 0U)
            return outLen + 1U > req.outCap ? 2 : 1;
        outLen += enc;
        ++ip;
        return 0;
    }
    if (req.kind == IconvKind::Passthrough) {
        if (outLen + 1U > req.outCap)
            return 2;
        req.out[outLen++] = req.in[ip++];
        return 0;
    }
    return 1;
}

} // namespace detail

/// @brief Convert bytes between supported codesets.
/// @param req Conversion buffers and mode.
/// @param outLen Output produced byte count.
/// @return 0 on success, 1 on invalid input (`EILSEQ`), 2 on output overflow (`E2BIG`).
/// @satisfies POSIX-2024-STR-001-29
inline int iconvConvert(const IconvRequest& req, size_t& outLen) noexcept
{
    outLen = 0U;
    if ((req.in == nullptr) || (req.out == nullptr))
        return 1;
    size_t ip = 0U;
    while (ip < req.inLen) {
        const int rc = detail::iconvStep(req, ip, outLen);
        if (rc != 0)
            return rc;
    }
    return 0;
}

/// @brief Classify an ordered codeset pair into a conversion kind.
/// @param from Source codeset name.
/// @param to Destination codeset name.
/// @return Conversion kind, or `IconvKind::Unsupported` when not supported.
/// @satisfies POSIX-2024-STR-001-29
inline IconvKind iconvPairKind(const char* from, const char* to) noexcept
{
    const detail::CodesetId src = detail::iconvClassifyCodec(from);
    const detail::CodesetId dst = detail::iconvClassifyCodec(to);
    if ((src == detail::CodesetId::Utf8) && (dst == detail::CodesetId::Utf8))
        return IconvKind::Utf8;
    if ((src == detail::CodesetId::Utf8) && (dst == detail::CodesetId::Ascii))
        return IconvKind::Ascii;
    if ((src == detail::CodesetId::Utf8) && (dst == detail::CodesetId::Latin1))
        return IconvKind::Utf8ToLatin1;
    if ((src == detail::CodesetId::Latin1) && (dst == detail::CodesetId::Utf8))
        return IconvKind::Latin1ToUtf8;
    if ((src == detail::CodesetId::Latin1) && (dst == detail::CodesetId::Latin1))
        return IconvKind::Passthrough;
    return IconvKind::Unsupported;
}

} // namespace victorios::libc
