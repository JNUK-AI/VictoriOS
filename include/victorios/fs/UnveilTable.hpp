#pragma once

#include "victorios/types/Freestanding.hpp"

#include <stddef.h>
#include <stdint.h>

/// @brief Bounded `unveil` subtree capability tables and canonical path matching.
namespace victorios::fs {

/// @brief Maximum `unveil` subtree rules per process table.
/// @satisfies VICTORIOS-MAC-002-01
inline constexpr size_t kMaxUnveilEntries = 16U;

/// @brief Maximum canonical path buffer capacity including null terminator.
/// @satisfies VICTORIOS-MAC-002-01
inline constexpr size_t kMaxUnveilPathLen = 256U;

/// @brief Maximum symbolic-link hops permitted during `unveil` access checks.
/// @satisfies VICTORIOS-MAC-002-01
inline constexpr uint32_t kMaxUnveilSymlinkDepth = 8U;

/// @brief Permission bits governing unveiled filesystem subtrees.
/// @satisfies VICTORIOS-MAC-002-01
enum class UnveilRights : uint8_t {
    /// @brief No permissions granted.
    None = 0U,
    /// @brief Read permission (`r`).
    Read = 1U,
    /// @brief Write permission (`w`).
    Write = 2U,
    /// @brief Create or remove permission (`c`).
    Create = 4U,
    /// @brief Execute permission (`x`).
    Exec = 8U
};

/// @brief One canonicalised `unveil` subtree entry and its permission bitmask.
/// @satisfies VICTORIOS-MAC-002-01
struct UnveilEntry {
    /// @brief Null-terminated absolute canonical prefix path.
    char path[kMaxUnveilPathLen] {};
    /// @brief Exact character length of `path` excluding null terminator.
    size_t pathLen { 0U };
    /// @brief Allowed `UnveilRights` bitmask.
    uint8_t rights { 0U };
    /// @brief True when this slot holds an active rule.
    bool active { false };
};

/// @brief Per-process bounded `unveil` subtree capability table.
/// @satisfies VICTORIOS-MAC-002-01
struct UnveilTable {
    /// @brief Static array of subtree rules.
    UnveilEntry entries[kMaxUnveilEntries] {};
    /// @brief Count of occupied rules in `[0, kMaxUnveilEntries]`.
    size_t count { 0U };
    /// @brief True once locked against adding new paths or widening rights.
    bool locked { false };

    /// @brief Validate and append one non-dot path segment into `out`.
    /// @param raw Input path string view.
    /// @param pos Segment start index.
    /// @param segLen Segment byte length.
    /// @param out Destination canonical buffer.
    /// @param len Current and updated output length.
    /// @return True when valid, or false on `..` escape or overflow.
    static constexpr bool appendSegment(
        victorios::types::StringView raw, size_t pos, size_t segLen, char out[kMaxUnveilPathLen], size_t& len) noexcept
    {
        const bool isDot    = (segLen == 1U) && (raw[pos] == '.');
        const bool isDotDot = (segLen == 2U) && (raw[pos] == '.') && (raw[pos + 1U] == '.');
        if (isDotDot) {
            return false;
        }
        if (isDot) {
            return true;
        }
        if ((len + 1U + segLen) >= kMaxUnveilPathLen) {
            return false;
        }
        out[len++] = '/';
        for (size_t i = 0U; i < segLen; ++i) {
            out[len++] = raw[pos + i];
        }
        return true;
    }

    /// @brief Return true when `e` exactly matches `canon[0..canonLen)`.
    /// @param e Table entry to test.
    /// @param canon Canonical path string.
    /// @param canonLen Length of `canon`.
    /// @return True on exact match.
    static constexpr bool exactMatch(const UnveilEntry& e, const char* canon, size_t canonLen) noexcept
    {
        if (!e.active || (e.pathLen != canonLen)) {
            return false;
        }
        for (size_t k = 0U; k < canonLen; ++k) {
            if (canon[k] != e.path[k]) {
                return false;
            }
        }
        return true;
    }

    /// @brief Validate that `raw` is a non-empty, bounded, absolute path free of embedded null bytes.
    /// @param raw Input path string view.
    /// @return True when valid for canonicalisation.
    static constexpr bool hasValidPrefix(victorios::types::StringView raw) noexcept
    {
        if (raw.empty() || (raw[0] != '/') || (raw.size() >= kMaxUnveilPathLen)) {
            return false;
        }
        for (size_t i = 0U; i < raw.size(); ++i) {
            if (raw[i] == '\0') {
                return false;
            }
        }
        return true;
    }

    /// @brief Return true when `e` matches `canon` on a path-component boundary.
    /// @param e Table entry to test.
    /// @param canon Canonical path string.
    /// @param canonLen Length of `canon`.
    /// @return True on prefix match.
    static constexpr bool prefixMatch(const UnveilEntry& e, const char* canon, size_t canonLen) noexcept
    {
        if (!e.active || (canonLen < e.pathLen)) {
            return false;
        }
        for (size_t k = 0U; k < e.pathLen; ++k) {
            if (canon[k] != e.path[k]) {
                return false;
            }
        }
        if ((e.pathLen == 1U) && (e.path[0] == '/')) {
            return true;
        }
        return (canonLen == e.pathLen) || (canon[e.pathLen] == '/');
    }
};

/// @brief Canonicalise an absolute path into `out`, rejecting `..` root escapes and overflow.
/// @param raw Input path string view (must begin with `/`).
/// @param out Destination buffer holding the canonical null-terminated path.
/// @param outLen Output canonical path length excluding null terminator.
/// @return True when valid and canonicalised cleanly.
/// @satisfies VICTORIOS-MAC-002-01
constexpr bool canonicaliseUnveilPath(
    victorios::types::StringView raw, char out[kMaxUnveilPathLen], size_t& outLen) noexcept
{
    outLen = 0U;
    if ((out == nullptr) || !UnveilTable::hasValidPrefix(raw)) {
        return false;
    }
    size_t len = 0U;
    size_t pos = 0U;
    while (pos < raw.size()) {
        if (raw[pos] == '/') {
            ++pos;
            continue;
        }
        size_t end = pos;
        while ((end < raw.size()) && (raw[end] != '/')) {
            ++end;
        }
        if (!UnveilTable::appendSegment(raw, pos, end - pos, out, len)) {
            return false;
        }
        pos = end;
    }
    out[len] = (len == 0U) ? '/' : '\0';
    len      = (len == 0U) ? 1U : len;
    out[len] = '\0';
    outLen   = len;
    return true;
}

/// @brief Add or attenuate one `unveil` subtree rule inside `tbl`.
/// @param tbl Mutable unveil capability table.
/// @param rawPath Raw absolute path prefix.
/// @param rights Allowed `UnveilRights` bitmask.
/// @return True when added or narrowed cleanly; false when locked or full.
/// @satisfies VICTORIOS-MAC-002-01
constexpr bool addUnveilRule(UnveilTable& tbl, victorios::types::StringView rawPath, uint8_t rights) noexcept
{
    char canon[kMaxUnveilPathLen] {};
    size_t canonLen = 0U;
    if (!canonicaliseUnveilPath(rawPath, canon, canonLen)) {
        return false;
    }
    const unsigned int masked = static_cast<unsigned int>(rights) & 0x0FU;
    for (size_t i = 0U; i < tbl.count; ++i) {
        if (!UnveilTable::exactMatch(tbl.entries[i], canon, canonLen)) {
            continue;
        }
        const unsigned int cur = static_cast<unsigned int>(tbl.entries[i].rights);
        if (tbl.locked && ((masked & ~cur) != 0U)) {
            return false;
        }
        tbl.entries[i].rights = static_cast<uint8_t>(cur & masked);
        return true;
    }
    if (tbl.locked || (tbl.count >= kMaxUnveilEntries)) {
        return false;
    }
    UnveilEntry& slot = tbl.entries[tbl.count++];
    for (size_t i = 0U; i <= canonLen; ++i) {
        slot.path[i] = canon[i];
    }
    slot.pathLen = canonLen;
    slot.rights  = static_cast<uint8_t>(masked);
    slot.active  = true;
    return true;
}

/// @brief Irrevocably lock `tbl` so missing paths and ambient root access deny by default.
/// @param tbl Mutable unveil capability table.
/// @satisfies VICTORIOS-MAC-002-04
constexpr void lockUnveilTable(UnveilTable& tbl) noexcept
{
    tbl.locked = true;
}

/// @brief Check whether `tbl` grants `reqRights` on `rawPath` within symlink depth limits.
/// @param tbl Active unveil capability table.
/// @param rawPath Candidate absolute path.
/// @param reqRights Requested `UnveilRights` bitmask.
/// @param symlinkDepth Current symlink recursion count.
/// @return True when access is permitted.
/// @satisfies VICTORIOS-MAC-002-04
constexpr bool checkUnveilAccess(
    const UnveilTable& tbl, victorios::types::StringView rawPath, uint8_t reqRights, uint32_t symlinkDepth) noexcept
{
    char canon[kMaxUnveilPathLen] {};
    size_t canonLen = 0U;
    if ((symlinkDepth > kMaxUnveilSymlinkDepth) || !canonicaliseUnveilPath(rawPath, canon, canonLen)) {
        return false;
    }
    if (!tbl.locked) {
        return true;
    }
    if (tbl.count > kMaxUnveilEntries) {
        return false;
    }
    size_t bestLen     = 0U;
    uint8_t bestRights = 0U;
    bool found         = false;
    for (size_t i = 0U; i < tbl.count; ++i) {
        const UnveilEntry& e = tbl.entries[i];
        if (UnveilTable::prefixMatch(e, canon, canonLen) && (!found || (e.pathLen >= bestLen))) {
            found      = true;
            bestLen    = e.pathLen;
            bestRights = e.rights;
        }
    }
    const unsigned int need = static_cast<unsigned int>(reqRights) & 0x0FU;
    return found && ((static_cast<unsigned int>(bestRights) & need) == need);
}

/// @brief Verify every path hop in a symlink resolution chain against `tbl`.
/// @param tbl Active unveil capability table.
/// @param chain Ordered absolute path hops ending with the final target path.
/// @param reqRights Requested `UnveilRights` bitmask.
/// @return True when chain depth is within bounds and every hop is permitted.
/// @satisfies VICTORIOS-MAC-002-04
constexpr bool checkUnveilPathChain(const UnveilTable& tbl,
    victorios::types::Span<const victorios::types::StringView> chain, uint8_t reqRights) noexcept
{
    if (chain.empty() || (chain.size() > (static_cast<size_t>(kMaxUnveilSymlinkDepth) + 1U))) {
        return false;
    }
    for (size_t hop = 0U; hop < chain.size(); ++hop) {
        if (!checkUnveilAccess(tbl, chain[hop], reqRights, static_cast<uint32_t>(hop))) {
            return false;
        }
    }
    return true;
}

} // namespace victorios::fs
