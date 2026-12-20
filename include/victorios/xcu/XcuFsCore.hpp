#pragma once

#include <stddef.h>
#include <stdint.h>

namespace victorios::xcu {

/// @brief Maximum bytes scanned by bounded filesystem utility helpers.
constexpr size_t kMaxFsUtilScan = 256U;

/// @brief Parse an octal or symbolic chmod mode string against a current mode.
/// @param spec Null-terminated mode specification string.
/// @param currentMode Existing permission bits.
/// @param outMode Resulting permission bits written on success.
/// @return True when the specification is valid.
inline bool parseChmodMode(const char* spec, uint32_t currentMode, uint32_t& outMode) noexcept
{
    outMode = currentMode & 07777U;
    if (spec == nullptr || spec[0] == '\0')
        return false;

    if (spec[0] >= '0' && spec[0] <= '7') {
        uint32_t val = 0U;
        for (size_t i = 0U; i < 8U; ++i) {
            const char ch = spec[i];
            if (ch == '\0') {
                outMode = val & 07777U;
                return true;
            }
            if (ch < '0' || ch > '7')
                return false;
            val = (val << 3U) | static_cast<uint32_t>(ch - '0');
        }
        return false;
    }

    uint32_t mode = currentMode & 07777U;
    size_t i = 0U;
    for (size_t clause = 0U; clause < 16U; ++clause) {
        uint32_t who = 0U;
        while (i < kMaxFsUtilScan) {
            const char ch = spec[i];
            if (ch == 'u')
                who |= 04700U;
            else if (ch == 'g')
                who |= 02070U;
            else if (ch == 'o')
                who |= 01007U;
            else if (ch == 'a')
                who |= 07777U;
            else
                break;
            ++i;
        }
        if (who == 0U)
            who = 07777U;

        bool sawOp = false;
        while (i < kMaxFsUtilScan) {
            const char op = spec[i];
            if (op != '+' && op != '-' && op != '=')
                break;
            sawOp = true;
            ++i;

            uint32_t bits = 0U;
            while (i < kMaxFsUtilScan) {
                const char p = spec[i];
                if (p == 'r')
                    bits |= 0444U;
                else if (p == 'w')
                    bits |= 0222U;
                else if (p == 'x')
                    bits |= 0111U;
                else if (p == 'X') {
                    if ((currentMode & 0170000U) == 0040000U || (mode & 0111U) != 0U)
                        bits |= 0111U;
                } else if (p == 's')
                    bits |= 06000U;
                else if (p == 't')
                    bits |= 01000U;
                else
                    break;
                ++i;
            }
            const uint32_t masked = bits & who;
            if (op == '+')
                mode |= masked;
            else if (op == '-')
                mode &= ~masked;
            else
                mode = (mode & ~who) | masked;
        }
        if (!sawOp)
            return false;
        if (i >= kMaxFsUtilScan)
            return false;
        if (spec[i] == '\0') {
            outMode = mode & 07777U;
            return true;
        }
        if (spec[i] != ',')
            return false;
        ++i;
    }
    return false;
}

/// @brief Parse a dd byte-size operand with optional `b`, `k`, or `m` suffix.
/// @param text Null-terminated size string.
/// @param outBytes Computed byte count written on success.
/// @return True when the string holds a valid non-overflowing size.
inline bool parseDdSize(const char* text, uint64_t& outBytes) noexcept
{
    outBytes = 0U;
    if (text == nullptr || text[0] == '\0')
        return false;

    uint64_t val = 0U;
    size_t i = 0U;
    while (i < 24U && text[i] >= '0' && text[i] <= '9') {
        const uint64_t digit = static_cast<uint64_t>(text[i] - '0');
        if (val > (UINT64_MAX - digit) / 10U)
            return false;
        val = val * 10U + digit;
        ++i;
    }
    if (i == 0U)
        return false;

    uint64_t mult = 1U;
    if (text[i] != '\0') {
        const char suf = text[i];
        if (text[i + 1U] != '\0')
            return false;
        if (suf == 'b')
            mult = 512U;
        else if (suf == 'k' || suf == 'K')
            mult = 1024U;
        else if (suf == 'm' || suf == 'M')
            mult = 1048576U;
        else
            return false;
    }
    if (val > UINT64_MAX / mult)
        return false;
    outBytes = val * mult;
    return true;
}

/// @brief Format a 10-character POSIX `ls -l` mode string with null terminator.
/// @param mode File type and permission bits.
/// @param out Output buffer of at least 11 bytes.
inline void formatLsMode(uint32_t mode, char out[11]) noexcept
{
    if (out == nullptr)
        return;
    const uint32_t ftype = mode & 0170000U;
    if (ftype == 0040000U)
        out[0] = 'd';
    else if (ftype == 0120000U)
        out[0] = 'l';
    else if (ftype == 0010000U)
        out[0] = 'p';
    else if (ftype == 0020000U)
        out[0] = 'c';
    else if (ftype == 0060000U)
        out[0] = 'b';
    else if (ftype == 0140000U)
        out[0] = 's';
    else
        out[0] = '-';

    out[1] = (mode & 0400U) != 0U ? 'r' : '-';
    out[2] = (mode & 0200U) != 0U ? 'w' : '-';
    out[3] = (mode & 04000U) != 0U ? ((mode & 0100U) != 0U ? 's' : 'S')
                                   : ((mode & 0100U) != 0U ? 'x' : '-');
    out[4] = (mode & 0040U) != 0U ? 'r' : '-';
    out[5] = (mode & 0020U) != 0U ? 'w' : '-';
    out[6] = (mode & 02000U) != 0U ? ((mode & 0010U) != 0U ? 's' : 'S')
                                   : ((mode & 0010U) != 0U ? 'x' : '-');
    out[7] = (mode & 0004U) != 0U ? 'r' : '-';
    out[8] = (mode & 0002U) != 0U ? 'w' : '-';
    out[9] = (mode & 01000U) != 0U ? ((mode & 0001U) != 0U ? 't' : 'T')
                                   : ((mode & 0001U) != 0U ? 'x' : '-');
    out[10] = '\0';
}

/// @brief Compute the POSIX `basename` slice for a path and optional suffix.
/// @param path Input path string.
/// @param suffix Optional trailing suffix to remove, or null.
/// @param outStart Output pointer to the start of the result slice.
/// @return Length of the result slice in bytes.
inline size_t computeBasename(const char* path, const char* suffix, const char*& outStart) noexcept
{
    static constexpr char kDot[] = ".";
    static constexpr char kSlash[] = "/";
    if (path == nullptr || path[0] == '\0') {
        outStart = kDot;
        return 1U;
    }

    size_t len = 0U;
    while (len < kMaxFsUtilScan && path[len] != '\0')
        ++len;

    while (len > 0U && path[len - 1U] == '/')
        --len;
    if (len == 0U) {
        outStart = kSlash;
        return 1U;
    }

    size_t start = len;
    while (start > 0U && path[start - 1U] != '/')
        --start;

    size_t baseLen = len - start;
    if (suffix != nullptr && suffix[0] != '\0') {
        size_t sufLen = 0U;
        while (sufLen < kMaxFsUtilScan && suffix[sufLen] != '\0')
            ++sufLen;
        if (sufLen < baseLen) {
            bool match = true;
            for (size_t i = 0U; i < sufLen; ++i) {
                if (path[start + baseLen - sufLen + i] != suffix[i]) {
                    match = false;
                    break;
                }
            }
            if (match)
                baseLen -= sufLen;
        }
    }

    outStart = &path[start];
    return baseLen;
}

/// @brief Compute the POSIX `dirname` slice for a path string.
/// @param path Input path string.
/// @param outStart Output pointer to the start of the result slice.
/// @return Length of the result slice in bytes.
inline size_t computeDirname(const char* path, const char*& outStart) noexcept
{
    static constexpr char kDot[] = ".";
    static constexpr char kSlash[] = "/";
    if (path == nullptr || path[0] == '\0') {
        outStart = kDot;
        return 1U;
    }

    size_t len = 0U;
    while (len < kMaxFsUtilScan && path[len] != '\0')
        ++len;

    while (len > 0U && path[len - 1U] == '/')
        --len;
    if (len == 0U) {
        outStart = kSlash;
        return 1U;
    }

    while (len > 0U && path[len - 1U] != '/')
        --len;
    if (len == 0U) {
        outStart = kDot;
        return 1U;
    }

    while (len > 1U && path[len - 1U] == '/')
        --len;

    outStart = path;
    return len;
}

} // namespace victorios::xcu
