#pragma once

#include <stddef.h>
#include <stdint.h>

namespace victorios::xcu {

/// @brief Maximum bytes scanned by bounded filesystem utility helpers.
constexpr size_t kMaxFsUtilScan = 256U;

/// @brief Internal helper routines for bounded filesystem utilities.
namespace detail {

/// @brief Compute bounded length of a null-terminated filesystem string.
/// @param s Null-terminated string pointer.
/// @return Byte count up to `kMaxFsUtilScan`.
/// @satisfies POSIX-2024-XCU-BASENAME
inline size_t fsBoundedLen(const char* s) noexcept
{
    size_t len = 0U;
    while ((len < kMaxFsUtilScan) && (s[len] != '\0'))
        ++len;
    return len;
}

/// @brief Parse an octal `chmod` permission specification.
/// @param spec Null-terminated octal digit string.
/// @param outMode Resulting permission bits written on success.
/// @return True when `spec` holds valid octal digits.
/// @satisfies POSIX-2024-XCU-BASENAME
inline bool parseChmodOctal(const char* spec, uint32_t& outMode) noexcept
{
    uint32_t val = 0U;
    for (size_t i = 0U; i < 8U; ++i) {
        const char ch = spec[i];
        if (ch == '\0') {
            outMode = val & 0xFFFU;
            return true;
        }
        if ((ch < '0') || (ch > '7'))
            return false;
        val = (val << 3U) | static_cast<uint32_t>(ch - '0');
    }
    return false;
}

/// @brief Parse the leading `u`, `g`, `o`, or `a` mask of a symbolic clause.
/// @param spec Mode specification string.
/// @param pos Current scan offset updated past who-letters.
/// @return Resulting bitmask, defaulting to `07777U`.
/// @satisfies POSIX-2024-XCU-BASENAME
inline uint32_t parseChmodWhoMask(const char* spec, size_t& pos) noexcept
{
    uint32_t who = 0U;
    while (pos < kMaxFsUtilScan) {
        const char ch = spec[pos];
        if (ch == 'u')
            who |= 0x9C0U;
        else if (ch == 'g')
            who |= 0x438U;
        else if (ch == 'o')
            who |= 0x207U;
        else if (ch == 'a')
            who |= 0xFFFU;
        else
            break;
        ++pos;
    }
    return who == 0U ? 0xFFFU : who;
}

/// @brief Parse permission letters following `+`, `-`, or `=`.
/// @param spec Mode specification string.
/// @param pos Current scan offset updated past permission letters.
/// @param currentMode Original file type and permission bits.
/// @param mode Working permission bits.
/// @return Accumulated permission bitmask.
/// @satisfies POSIX-2024-XCU-BASENAME
inline uint32_t parseChmodPermBits(const char* spec, size_t& pos, uint32_t currentMode, uint32_t mode) noexcept
{
    uint32_t bits = 0U;
    while (pos < kMaxFsUtilScan) {
        const char p = spec[pos];
        if (p == 'r')
            bits |= 0x124U;
        else if (p == 'w')
            bits |= 0x92U;
        else if (p == 'x')
            bits |= 0x49U;
        else if (p == 'X') {
            if (((currentMode & 0xF000U) == 0x4000U) || ((mode & 0x49U) != 0U))
                bits |= 0x49U;
        } else if (p == 's')
            // else: intentionally unhandled
            bits |= 0xC00U;
        else if (p == 't')
            bits |= 0x200U;
        else
            break;
        ++pos;
    }
    return bits;
}

/// @brief Apply one symbolic `chmod` operator to the working mode.
/// @param op Operator character (`+`, `-`, or `=`).
/// @param who Target permission mask.
/// @param bits Requested permission bits.
/// @param mode Working permission bits updated in place.
/// @satisfies POSIX-2024-XCU-BASENAME
inline void applyChmodOp(char op, uint32_t who, uint32_t bits, uint32_t& mode) noexcept
{
    const uint32_t masked = bits & who;
    if (op == '+')
        mode |= masked;
    else if (op == '-')
        mode &= ~masked;
    else
        mode = (mode & ~who) | masked;
}

/// @brief Parse and apply one comma-separated symbolic `chmod` clause.
/// @param spec Mode specification string.
/// @param pos Current scan offset updated to the clause terminator.
/// @param currentMode Original file type and permission bits.
/// @param mode Working permission bits updated in place.
/// @return True when the clause contains at least one operator.
/// @satisfies POSIX-2024-XCU-BASENAME
inline bool parseChmodClause(const char* spec, size_t& pos, uint32_t currentMode, uint32_t& mode) noexcept
{
    const uint32_t who = parseChmodWhoMask(spec, pos);
    bool sawOp         = false;
    while (pos < kMaxFsUtilScan) {
        const char op = spec[pos];
        if ((op != '+') && (op != '-') && (op != '='))
            break;
        sawOp = true;
        ++pos;
        const uint32_t bits = parseChmodPermBits(spec, pos, currentMode, mode);
        applyChmodOp(op, who, bits, mode);
    }
    return sawOp;
}

/// @brief Resolve an optional single-character `dd` size multiplier suffix.
/// @param suffix Pointer to the trailing suffix string.
/// @param outMult Multiplier written on success.
/// @return True when the suffix is empty or recognised.
/// @satisfies POSIX-2024-XCU-BASENAME
inline bool parseDdMultiplier(const char* suffix, uint64_t& outMult) noexcept
{
    outMult = 1U;
    if (suffix[0] == '\0')
        return true;
    if (suffix[1] != '\0')
        return false;
    if (suffix[0] == 'b')
        outMult = 512U;
    else if ((suffix[0] == 'k') || (suffix[0] == 'K'))
        outMult = 1024U;
    else if ((suffix[0] == 'm') || (suffix[0] == 'M'))
        outMult = 1048576U;
    else
        return false;
    return true;
}

/// @brief Map POSIX file type bits to the leading `ls -l` character.
/// @param mode File type and permission bits.
/// @return Single-character file type indicator.
/// @satisfies POSIX-2024-XCU-BASENAME
inline char lsFileTypeChar(uint32_t mode) noexcept
{
    /// @brief Mapping from file type mask to `ls -l` character.
    struct TypeEntry {
        /// @brief Masked file type bits.
        uint32_t bits;
        /// @brief Display character for this file type.
        char ch;
    };
    static constexpr TypeEntry kTypes[] = { { 0x4000U, 'd' }, { 0xA000U, 'l' }, { 0x1000U, 'p' }, { 0x2000U, 'c' },
        { 0x6000U, 'b' }, { 0xC000U, 's' } };
    const uint32_t ftype                = mode & 0xF000U;
    for (const TypeEntry& entry : kTypes) {
        if (ftype == entry.bits)
            return entry.ch;
    }
    return '-';
}

/// @brief Descriptor for one `ls -l` permission triad.
/// @satisfies POSIX-2024-XCU-BASENAME
struct LsTriadSpec {
    /// @brief Read permission bitmask.
    uint32_t readBit;
    /// @brief Write permission bitmask.
    uint32_t writeBit;
    /// @brief Execute permission bitmask.
    uint32_t execBit;
    /// @brief Special mode bitmask (`setuid`, `setgid`, or sticky).
    uint32_t specialBit;
    /// @brief Lowercase indicator when execute and special bits are both set.
    char lowerSpecial;
    /// @brief Uppercase indicator when only the special bit is set.
    char upperSpecial;
};

/// @brief Format one three-character `ls -l` permission triad.
/// @param mode File permission bits.
/// @param spec Bitmask specification for this triad.
/// @param dst Destination buffer of at least three bytes.
/// @satisfies POSIX-2024-XCU-BASENAME
inline void formatLsTriad(uint32_t mode, const LsTriadSpec& spec, char* dst) noexcept
{
    dst[0]             = (mode & spec.readBit) != 0U ? 'r' : '-';
    dst[1]             = (mode & spec.writeBit) != 0U ? 'w' : '-';
    const bool hasExec = (mode & spec.execBit) != 0U;
    if ((mode & spec.specialBit) != 0U)
        dst[2] = hasExec ? spec.lowerSpecial : spec.upperSpecial;
    else
        dst[2] = hasExec ? 'x' : '-';
}

/// @brief Strip a matching trailing suffix from a `basename` slice when shorter than the base.
/// @param base Start of the base component.
/// @param baseLen Length of the base component.
/// @param suffix Optional trailing suffix string.
/// @return Adjusted component length in bytes.
/// @satisfies POSIX-2024-XCU-CAT
inline size_t stripBasenameSuffix(const char* base, size_t baseLen, const char* suffix) noexcept
{
    if ((suffix == nullptr) || (suffix[0] == '\0'))
        return baseLen;
    const size_t sufLen = fsBoundedLen(suffix);
    if (sufLen >= baseLen)
        return baseLen;
    for (size_t i = 0U; i < sufLen; ++i) {
        if (base[baseLen - sufLen + i] != suffix[i])
            return baseLen;
    }
    return baseLen - sufLen;
}

} // namespace detail

/// @brief Parse an octal or symbolic chmod mode string against a current mode.
/// @param spec Null-terminated mode specification string.
/// @param currentMode Existing permission bits.
/// @param outMode Resulting permission bits written on success.
/// @return True when the specification is valid.
/// @satisfies POSIX-2024-XCU-CAT
inline bool parseChmodMode(const char* spec, uint32_t currentMode, uint32_t& outMode) noexcept
{
    outMode = currentMode & 0xFFFU;
    if ((spec == nullptr) || (spec[0] == '\0'))
        return false;
    if ((spec[0] >= '0') && (spec[0] <= '7'))
        return detail::parseChmodOctal(spec, outMode);

    uint32_t mode = currentMode & 0xFFFU;
    size_t i      = 0U;
    for (size_t clause = 0U; clause < 16U; ++clause) {
        if (!detail::parseChmodClause(spec, i, currentMode, mode) || (i >= kMaxFsUtilScan))
            return false;
        if (spec[i] == '\0') {
            outMode = mode & 0xFFFU;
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
/// @satisfies POSIX-2024-XCU-CAT
inline bool parseDdSize(const char* text, uint64_t& outBytes) noexcept
{
    outBytes = 0U;
    if ((text == nullptr) || (text[0] == '\0'))
        return false;

    uint64_t val = 0U;
    size_t i     = 0U;
    while ((i < 24U) && (text[i] >= '0') && (text[i] <= '9')) {
        const uint64_t digit = static_cast<uint64_t>(text[i] - '0');
        if (val > (UINT64_MAX - digit) / 10U)
            return false;
        val = val * 10U + digit;
        ++i;
    }
    uint64_t mult = 1U;
    if ((i == 0U) || !detail::parseDdMultiplier(&text[i], mult))
        return false;
    if (val > UINT64_MAX / mult)
        return false;
    outBytes = val * mult;
    return true;
}

/// @brief Format a 10-character POSIX `ls -l` mode string with null terminator.
/// @param mode File type and permission bits.
/// @param out Output buffer of at least 11 bytes.
/// @satisfies POSIX-2024-XCU-CAT
inline void formatLsMode(uint32_t mode, char out[11]) noexcept
{
    if (out == nullptr)
        return;
    static constexpr detail::LsTriadSpec kTriads[3] = { { 0x100U, 0x80U, 0x40U, 0x800U, 's', 'S' },
        { 0x20U, 0x10U, 0x8U, 0x400U, 's', 'S' }, { 0x4U, 0x2U, 0x1U, 0x200U, 't', 'T' } };
    out[0]                                          = detail::lsFileTypeChar(mode);
    for (size_t i = 0U; i < 3U; ++i)
        detail::formatLsTriad(mode, kTriads[i], &out[1U + i * 3U]);
    out[10] = '\0';
}

/// @brief Compute the POSIX `basename` slice for a path and optional suffix.
/// @param path Input path string.
/// @param suffix Optional trailing suffix to remove, or null.
/// @param outStart Output pointer to the start of the result slice.
/// @return Length of the result slice in bytes.
/// @satisfies POSIX-2024-XCU-CAT
inline size_t computeBasename(const char* path, const char* suffix, const char*& outStart) noexcept
{
    static constexpr char kDot[]   = ".";
    static constexpr char kSlash[] = "/";
    if ((path == nullptr) || (path[0] == '\0')) {
        outStart = kDot;
        return 1U;
    }

    size_t len = detail::fsBoundedLen(path);
    while ((len > 0U) && (path[len - 1U] == '/'))
        --len;
    if (len == 0U) {
        outStart = kSlash;
        return 1U;
    }

    size_t start = len;
    while ((start > 0U) && (path[start - 1U] != '/'))
        --start;

    outStart = &path[start];
    return detail::stripBasenameSuffix(outStart, len - start, suffix);
}

/// @brief Compute the POSIX `dirname` slice for a path string.
/// @param path Input path string.
/// @param outStart Output pointer to the start of the result slice.
/// @return Length of the result slice in bytes.
/// @satisfies POSIX-2024-XCU-CAT
inline size_t computeDirname(const char* path, const char*& outStart) noexcept
{
    static constexpr char kDot[]   = ".";
    static constexpr char kSlash[] = "/";
    if ((path == nullptr) || (path[0] == '\0')) {
        outStart = kDot;
        return 1U;
    }

    size_t len = detail::fsBoundedLen(path);
    while ((len > 0U) && (path[len - 1U] == '/'))
        --len;
    if (len == 0U) {
        outStart = kSlash;
        return 1U;
    }

    while ((len > 0U) && (path[len - 1U] != '/'))
        --len;
    if (len == 0U) {
        outStart = kDot;
        return 1U;
    }

    while ((len > 1U) && (path[len - 1U] == '/'))
        --len;

    outStart = path;
    return len;
}

} // namespace victorios::xcu
