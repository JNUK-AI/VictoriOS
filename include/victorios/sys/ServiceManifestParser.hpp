#pragma once

#include "victorios/sys/ServiceManifest.hpp"

#include <stddef.h>
#include <stdint.h>

/// @brief Zero-allocation JSON parser and posture-enforced confinement compiler for version-two service manifests.
namespace victorios::sys {

/// @brief Verify pinned executable digest against active deployment posture rules.
/// @param manifest Parsed service manifest.
/// @param posture Active deployment posture policy.
/// @param actualDigest Measured 32-byte digest of the target executable.
/// @param outAuditWarning Output flag set true when permissive posture allows an unpinned binary.
/// @return `ServiceManifestError::Ok` when allowed, or digest failure code.
/// @satisfies VICTORIOS-SVC-001-02
constexpr ServiceManifestError verifyServiceBinaryDigest(const ServiceManifest& manifest, const PosturePolicy& posture,
    const uint8_t actualDigest[kServiceDigestBytes], bool& outAuditWarning) noexcept
{
    outAuditWarning = false;
    if (!manifest.hasDigest) {
        if (posture.requireSignedExec) {
            return ServiceManifestError::DigestRequired;
        }
        outAuditWarning = true;
        return ServiceManifestError::Ok;
    }
    if (actualDigest == nullptr) {
        return ServiceManifestError::DigestMismatch;
    }
    unsigned int diff = 0U;
    for (size_t i = 0U; i < kServiceDigestBytes; ++i) {
        const unsigned int lhs = static_cast<unsigned int>(manifest.binaryDigest[i]);
        const unsigned int rhs = static_cast<unsigned int>(actualDigest[i]);
        diff |= (lhs ^ rhs);
    }
    return (diff == 0U) ? ServiceManifestError::Ok : ServiceManifestError::DigestMismatch;
}

/// @brief Compile monotonic spawn-time confinement ceilings for a version-two service manifest.
/// @param manifest Parsed service manifest.
/// @param posture Active deployment posture policy.
/// @param out Destination confinement bundle.
/// @return True when manifest version and embedded confinement rules compile cleanly.
/// @satisfies VICTORIOS-SVC-001-02
constexpr bool compileServiceConfinement(
    const ServiceManifest& manifest, const PosturePolicy& posture, ConfinementBundle& out) noexcept
{
    if ((manifest.manifestVersion != 2U) || (manifest.provideCount > kMaxServiceProvides)
        || (manifest.requireCount > kMaxServiceRequires)) {
        return false;
    }
    return compileManifestConfinement(manifest.base, posture, out);
}

/// @brief Zero-allocation parser for unified version-two JSON service manifests.
/// @satisfies VICTORIOS-SVC-001-02
class ServiceManifestParser {
public:
    /// @brief Parse a bounded version-two service manifest JSON document.
    /// @param input Raw JSON manifest bytes.
    /// @param out Destination parsed service manifest.
    /// @return `ServiceManifestError::Ok` on success, or specific error code.
    /// @satisfies VICTORIOS-SVC-001-02
    static constexpr ServiceManifestError parse(
        victorios::types::Span<const uint8_t> input, ServiceManifest& out) noexcept
    {
        resetManifest(out);
        if (input.empty()) {
            return ServiceManifestError::EmptyInput;
        }
        if (input.size() > kMaxInputBytes) {
            return ServiceManifestError::BoundsExceeded;
        }
        Cursor cur { input, 0U };
        uint32_t seen                = 0U;
        const ServiceManifestError r = parseObject(cur, kMaxTopFields, false,
            [&](victorios::types::StringView key) noexcept { return applyTopField(cur, key, out, seen); });
        if (r != ServiceManifestError::Ok) {
            return r;
        }
        skipWs(cur);
        if (cur.pos != cur.bytes.size()) {
            return ServiceManifestError::SyntaxError;
        }
        if ((seen & 0x1FU) != 0x1FU) {
            return ServiceManifestError::MissingRequired;
        }
        out.base.version = 1U;
        return ServiceManifestError::Ok;
    }

private:
    /// @brief Maximum raw JSON manifest byte size (`8 kB`).
    static constexpr size_t kMaxInputBytes = 8192U;
    /// @brief Maximum top-level key-value entries scanned.
    static constexpr size_t kMaxTopFields = 16U;
    /// @brief Maximum nested object fields or array elements scanned.
    static constexpr size_t kMaxListSteps = 20U;

    /// @brief Bounded byte-stream cursor.
    /// @satisfies VICTORIOS-SVC-001-02
    struct Cursor {
        /// @brief Read-only input span.
        victorios::types::Span<const uint8_t> bytes;
        /// @brief Current byte offset.
        size_t pos { 0U };
    };

    /// @brief Static enum keyword entry.
    /// @satisfies VICTORIOS-SVC-001-02
    struct KeywordEntry {
        /// @brief Null-terminated ASCII token.
        const char* text;
        /// @brief Byte length excluding null terminator.
        size_t len;
    };

    /// @brief Reset manifest fields explicitly and initialise default `"root"` supervisor.
    /// @param out Target service manifest.
    static constexpr void resetManifest(ServiceManifest& out) noexcept
    {
        out.base.name[0]               = '\0';
        out.base.version               = 0U;
        out.base.pledgeMask            = 0U;
        out.base.unveilCount           = 0U;
        out.base.socketCount           = 0U;
        out.manifestVersion            = 0U;
        out.binaryPath[0]              = '\0';
        out.hasDigest                  = false;
        static constexpr char kRoot[5] = "root";
        for (size_t i = 0U; i < 5U; ++i) {
            out.supervisorName[i] = kRoot[i];
        }
        out.tier               = ServiceTier::Supervised;
        out.criticality        = ServiceCriticality::Important;
        out.strategy           = SupervisionStrategy::OneForOne;
        out.readinessMode      = ServiceReadinessMode::NotifyFd;
        out.readinessTimeoutMs = 5000U;
        out.stdioMode          = ServiceStdioMode::RingBuffer;
        out.maxRestarts        = 3U;
        out.baseBackoffMs      = 200U;
        out.provideCount       = 0U;
        out.requireCount       = 0U;
        for (size_t i = 0U; i < kServiceDigestBytes; ++i) {
            out.binaryDigest[i] = 0U;
        }
    }

    /// @brief Compare a `StringView` against a literal string.
    /// @param sv Candidate view. @param lit Literal pointer. @param len Literal length. @return True on match.
    static constexpr bool eq(victorios::types::StringView sv, const char* lit, size_t len) noexcept
    {
        if (sv.size() != len) {
            return false;
        }
        for (size_t i = 0U; i < len; ++i) {
            if (sv[i] != lit[i]) {
                return false;
            }
        }
        return true;
    }

    /// @brief Advance cursor past bounded ASCII whitespace characters.
    /// @param cur Active cursor.
    static constexpr void skipWs(Cursor& cur) noexcept
    {
        for (size_t step = 0U; (step < 64U) && (cur.pos < cur.bytes.size()); ++step) {
            const uint8_t c = cur.bytes[cur.pos];
            if ((c == ' ') || (c == '\t') || (c == '\r') || (c == '\n')) {
                ++cur.pos;
            } else {
                break;
            }
        }
    }

    /// @brief Consume one expected delimiter after skipping whitespace.
    /// @param cur Active cursor. @param ch Expected byte. @return True when matched.
    static constexpr bool consumeChar(Cursor& cur, char ch) noexcept
    {
        skipWs(cur);
        if ((cur.pos >= cur.bytes.size()) || (cur.bytes[cur.pos] != static_cast<uint8_t>(ch))) {
            return false;
        }
        ++cur.pos;
        return true;
    }

    /// @brief Check for closing delimiter or comma separator.
    /// @param cur Active cursor. @param closer Closing delimiter. @return `1` on closer, `0` on comma, `-1` on error.
    static constexpr int closeOrComma(Cursor& cur, char closer) noexcept
    {
        if (consumeChar(cur, closer)) {
            return 1;
        }
        return consumeChar(cur, ',') ? 0 : -1;
    }

    /// @brief Parse a bounded JSON object calling `onField(key)` for each member.
    /// @tparam Fn Callable accepting `StringView` and returning `ServiceManifestError`.
    /// @param cur Active cursor. @param maxFields Bound. @param allowEmpty Allow `{}`. @param onField Field handler.
    /// @return `ServiceManifestError::Ok` on success.
    template <typename Fn>
    static constexpr ServiceManifestError parseObject(
        Cursor& cur, size_t maxFields, bool allowEmpty, Fn onField) noexcept
    {
        if (!consumeChar(cur, '{')) {
            return ServiceManifestError::SyntaxError;
        }
        if (allowEmpty && consumeChar(cur, '}')) {
            return ServiceManifestError::Ok;
        }
        for (size_t step = 0U; step < maxFields; ++step) {
            char key[24] {};
            size_t klen                   = 0U;
            const ServiceManifestError kr = readKeyColon(cur, key, sizeof(key), klen);
            const ServiceManifestError fr
                = (kr == ServiceManifestError::Ok) ? onField(victorios::types::StringView(key, klen)) : kr;
            if (fr != ServiceManifestError::Ok) {
                return fr;
            }
            const int sep = closeOrComma(cur, '}');
            if (sep != 0) {
                return (sep > 0) ? ServiceManifestError::Ok : ServiceManifestError::SyntaxError;
            }
        }
        return ServiceManifestError::BoundsExceeded;
    }

    /// @brief Parse a bounded JSON array calling `onElem()` for each element.
    /// @tparam Fn Callable returning `ServiceManifestError`.
    /// @param cur Active cursor. @param maxElems Bound. @param onElem Element handler.
    /// @return `ServiceManifestError::Ok` on success.
    template <typename Fn>
    static constexpr ServiceManifestError parseArray(Cursor& cur, size_t maxElems, Fn onElem) noexcept
    {
        if (!consumeChar(cur, '[')) {
            return ServiceManifestError::SyntaxError;
        }
        if (consumeChar(cur, ']')) {
            return ServiceManifestError::Ok;
        }
        for (size_t step = 0U; step < maxElems; ++step) {
            const ServiceManifestError rc = onElem();
            if (rc != ServiceManifestError::Ok) {
                return rc;
            }
            const int sep = closeOrComma(cur, ']');
            if (sep != 0) {
                return (sep > 0) ? ServiceManifestError::Ok : ServiceManifestError::SyntaxError;
            }
        }
        return ServiceManifestError::BoundsExceeded;
    }

    /// @brief Read a bounded ASCII JSON string literal.
    /// @param cur Active cursor. @param dst Destination buffer. @param cap Buffer size. @param outLen Written length.
    /// @return `ServiceManifestError::Ok` on success.
    static constexpr ServiceManifestError readString(Cursor& cur, char* dst, size_t cap, size_t& outLen) noexcept
    {
        outLen = 0U;
        if (!consumeChar(cur, '"')) {
            return ServiceManifestError::SyntaxError;
        }
        for (size_t step = 0U; (step < cap) && (cur.pos < cur.bytes.size()); ++step) {
            const uint8_t ch = cur.bytes[cur.pos++];
            if (ch == '"') {
                dst[outLen] = '\0';
                return ServiceManifestError::Ok;
            }
            if ((ch < 0x20U) || (ch == '\\') || (ch > 0x7EU)) {
                return ServiceManifestError::SyntaxError;
            }
            if (outLen + 1U >= cap) {
                return ServiceManifestError::BoundsExceeded;
            }
            dst[outLen++] = static_cast<char>(ch);
        }
        return (cur.pos < cur.bytes.size()) ? ServiceManifestError::BoundsExceeded : ServiceManifestError::SyntaxError;
    }

    /// @brief Read an object key string followed by `:`.
    /// @param cur Active cursor. @param dst Key buffer. @param cap Key capacity. @param outLen Key length.
    /// @return `ServiceManifestError::Ok` on success.
    static constexpr ServiceManifestError readKeyColon(Cursor& cur, char* dst, size_t cap, size_t& outLen) noexcept
    {
        const ServiceManifestError rc = readString(cur, dst, cap, outLen);
        return (rc != ServiceManifestError::Ok)
            ? rc
            : (consumeChar(cur, ':') ? ServiceManifestError::Ok : ServiceManifestError::SyntaxError);
    }

    /// @brief Read a non-negative 32-bit decimal integer literal.
    /// @param cur Active cursor. @param outVal Parsed integer. @return `ServiceManifestError::Ok` on success.
    static constexpr ServiceManifestError readU32(Cursor& cur, uint32_t& outVal) noexcept
    {
        skipWs(cur);
        if ((cur.pos >= cur.bytes.size()) || (cur.bytes[cur.pos] < '0') || (cur.bytes[cur.pos] > '9')) {
            return ServiceManifestError::SyntaxError;
        }
        uint64_t acc = 0ULL;
        for (size_t d = 0U; (d < 12U) && (cur.pos < cur.bytes.size()); ++d) {
            const uint8_t ch = cur.bytes[cur.pos];
            if ((ch < '0') || (ch > '9')) {
                break;
            }
            ++cur.pos;
            acc = (acc * 10ULL) + static_cast<uint64_t>(ch - '0');
            if (acc > 0xFFFFFFFFULL) {
                return ServiceManifestError::BoundsExceeded;
            }
        }
        if ((cur.pos < cur.bytes.size()) && (cur.bytes[cur.pos] >= '0') && (cur.bytes[cur.pos] <= '9')) {
            return ServiceManifestError::BoundsExceeded;
        }
        outVal = static_cast<uint32_t>(acc);
        return ServiceManifestError::Ok;
    }

    /// @brief Read a bounded integer inside `[minVal, maxVal]`.
    /// @param cur Active cursor. @param minVal Floor. @param maxVal Ceiling. @param outVal Destination.
    /// @return `ServiceManifestError::Ok` on success.
    static constexpr ServiceManifestError readBoundedU32(
        Cursor& cur, uint32_t minVal, uint32_t maxVal, uint32_t& outVal) noexcept
    {
        uint32_t val                  = 0U;
        const ServiceManifestError rc = readU32(cur, val);
        if ((rc != ServiceManifestError::Ok) || (val < minVal) || (val > maxVal)) {
            return (rc != ServiceManifestError::Ok) ? rc : ServiceManifestError::BoundsExceeded;
        }
        outVal = val;
        return ServiceManifestError::Ok;
    }

    /// @brief Read a JSON boolean literal (`true` or `false`).
    /// @param cur Active cursor. @param outVal Parsed boolean. @return `ServiceManifestError::Ok` on success.
    static constexpr ServiceManifestError readBool(Cursor& cur, bool& outVal) noexcept
    {
        skipWs(cur);
        const char* p    = static_cast<const char*>(static_cast<const void*>(cur.bytes.data() + cur.pos));
        const size_t rem = cur.bytes.size() - cur.pos;
        if ((rem >= 4U) && eq(victorios::types::StringView(p, 4U), "true", 4U)) {
            cur.pos += 4U;
            outVal = true;
            return ServiceManifestError::Ok;
        }
        if ((rem >= 5U) && eq(victorios::types::StringView(p, 5U), "false", 5U)) {
            cur.pos += 5U;
            outVal = false;
            return ServiceManifestError::Ok;
        }
        return ServiceManifestError::SyntaxError;
    }

    /// @brief Decode one hexadecimal nibble character.
    /// @param ch ASCII character. @param outNibble Decoded nibble in `[0, 15]`. @return True when valid hex.
    static constexpr bool hexNibble(char ch, uint8_t& outNibble) noexcept
    {
        if ((ch >= '0') && (ch <= '9')) {
            outNibble = static_cast<uint8_t>(ch - '0');
            return true;
        }
        const bool lower = (ch >= 'a') && (ch <= 'f');
        if (lower || ((ch >= 'A') && (ch <= 'F'))) {
            outNibble = static_cast<uint8_t>(10U + static_cast<uint8_t>(ch - (lower ? 'a' : 'A')));
            return true;
        }
        return false;
    }

    /// @brief Read a 64-character hexadecimal digest string.
    /// @param cur Active cursor. @param outDigest 32-byte digest destination. @return `ServiceManifestError::Ok` on
    /// success.
    static constexpr ServiceManifestError readDigestHex(Cursor& cur, uint8_t outDigest[kServiceDigestBytes]) noexcept
    {
        char hex[65] {};
        size_t len                    = 0U;
        const ServiceManifestError rc = readString(cur, hex, sizeof(hex), len);
        if ((rc != ServiceManifestError::Ok) || (len != 64U)) {
            return (rc != ServiceManifestError::Ok) ? rc : ServiceManifestError::InvalidValue;
        }
        for (size_t i = 0U; i < kServiceDigestBytes; ++i) {
            uint8_t hi = 0U;
            uint8_t lo = 0U;
            if (!hexNibble(hex[i * 2U], hi) || !hexNibble(hex[(i * 2U) + 1U], lo)) {
                return ServiceManifestError::InvalidValue;
            }
            outDigest[i] = static_cast<uint8_t>((static_cast<unsigned int>(hi) << 4U) | static_cast<unsigned int>(lo));
        }
        return ServiceManifestError::Ok;
    }

    /// @brief Match a JSON string token against a bounded enum keyword table.
    /// @param cur Active cursor. @param table Allowed tokens. @param count Table length. @param outIdx Matched index.
    /// @return `ServiceManifestError::Ok` on success.
    static constexpr ServiceManifestError readEnumIndex(
        Cursor& cur, const KeywordEntry* table, size_t count, uint8_t& outIdx) noexcept
    {
        char buf[24] {};
        size_t len                    = 0U;
        const ServiceManifestError rc = readString(cur, buf, sizeof(buf), len);
        if (rc != ServiceManifestError::Ok) {
            return rc;
        }
        const victorios::types::StringView tok(buf, len);
        for (size_t i = 0U; i < count; ++i) {
            if (eq(tok, table[i].text, table[i].len)) {
                outIdx = static_cast<uint8_t>(i);
                return ServiceManifestError::Ok;
            }
        }
        return ServiceManifestError::InvalidValue;
    }

    /// @brief Read a non-empty string or canonical absolute path into `dst`.
    /// @param cur Active cursor.
    /// @param dst Destination buffer.
    /// @param cap Buffer capacity.
    /// @param minLen Minimum accepted length.
    /// @param requireSlash True when first byte must equal slash.
    /// @return `ServiceManifestError::Ok` on success.
    static constexpr ServiceManifestError readValidatedString(
        Cursor& cur, char* dst, size_t cap, size_t minLen, bool requireSlash) noexcept
    {
        size_t len                    = 0U;
        const ServiceManifestError rc = readString(cur, dst, cap, len);
        if (rc != ServiceManifestError::Ok) {
            return rc;
        }
        if ((len < minLen) || (requireSlash && (dst[0] != '/'))) {
            return ServiceManifestError::InvalidValue;
        }
        return ServiceManifestError::Ok;
    }

    /// @brief Record `bit` in `seen` and return false when already present.
    /// @param seen Field presence bitmask. @param bit Bit to claim. @return True on first occurrence.
    static constexpr bool claimBit(uint32_t& seen, uint32_t bit) noexcept
    {
        if ((seen & bit) != 0U) {
            return false;
        }
        seen |= bit;
        return true;
    }

    /// @brief Apply one top-level manifest field.
    /// @param cur Active cursor. @param key Field name. @param out Target manifest. @param seen Required bitmask.
    /// @return `ServiceManifestError::Ok` on success.
    static constexpr ServiceManifestError applyTopField(
        Cursor& cur, victorios::types::StringView key, ServiceManifest& out, uint32_t& seen) noexcept
    {
        if (eq(key, "name", 4U)) {
            return claimBit(seen, 0x01U) ? readValidatedString(cur, out.base.name, kMaxManifestNameLen, 1U, false)
                                         : ServiceManifestError::SyntaxError;
        }
        if (eq(key, "version", 7U)) {
            if (!claimBit(seen, 0x02U)) {
                return ServiceManifestError::SyntaxError;
            }
            uint32_t ver                  = 0U;
            const ServiceManifestError rc = readU32(cur, ver);
            if ((rc != ServiceManifestError::Ok) || (ver != 2U)) {
                return (rc != ServiceManifestError::Ok) ? rc : ServiceManifestError::InvalidValue;
            }
            out.manifestVersion = ver;
            return ServiceManifestError::Ok;
        }
        if (eq(key, "binary", 6U)) {
            return claimBit(seen, 0x04U) ? readValidatedString(cur, out.binaryPath, kMaxServiceBinaryPathLen, 2U, true)
                                         : ServiceManifestError::SyntaxError;
        }
        return applyTopRemainingField(cur, key, out, seen);
    }

    /// @brief Apply remaining top-level manifest fields (`binary_sha256`, `pledge`, `unveil`, `sockets`, `service`).
    /// @param cur Active cursor. @param key Field name. @param out Target manifest. @param seen Required bitmask.
    /// @return `ServiceManifestError::Ok` on success.
    static constexpr ServiceManifestError applyTopRemainingField(
        Cursor& cur, victorios::types::StringView key, ServiceManifest& out, uint32_t& seen) noexcept
    {
        if (eq(key, "binary_sha256", 13U)) {
            if (!claimBit(seen, 0x20U)) {
                return ServiceManifestError::SyntaxError;
            }
            const ServiceManifestError rc = readDigestHex(cur, out.binaryDigest);
            out.hasDigest                 = (rc == ServiceManifestError::Ok);
            return rc;
        }
        if (eq(key, "pledge", 6U)) {
            return claimBit(seen, 0x08U) ? parsePledgeArray(cur, out.base) : ServiceManifestError::SyntaxError;
        }
        if (eq(key, "service", 7U)) {
            if (!claimBit(seen, 0x10U)) {
                return ServiceManifestError::SyntaxError;
            }
            uint32_t svcSeen = 0U;
            return parseObject(cur, kMaxListSteps, true,
                [&](victorios::types::StringView sk) noexcept { return applyServiceField(cur, sk, out, svcSeen); });
        }
        if (eq(key, "unveil", 6U)) {
            return claimBit(seen, 0x40U) ? parseUnveilArray(cur, out.base) : ServiceManifestError::SyntaxError;
        }
        if (eq(key, "sockets", 7U)) {
            return claimBit(seen, 0x80U) ? parseSocketArray(cur, out.base) : ServiceManifestError::SyntaxError;
        }
        return ServiceManifestError::UnsupportedKeyword;
    }

    /// @brief Parse the bounded `pledge` promise array into `AppManifest::pledgeMask`.
    /// @param cur Active cursor. @param base Target base manifest. @return `ServiceManifestError::Ok` on success.
    static constexpr ServiceManifestError parsePledgeArray(Cursor& cur, AppManifest& base) noexcept
    {
        static constexpr KeywordEntry kPledges[10]
            = { { "stdio", 5U }, { "compute", 7U }, { "loopback", 8U }, { "net_client", 10U }, { "net_server", 10U },
                  { "fs_read", 7U }, { "fs_write", 8U }, { "exec", 4U }, { "ipc", 3U }, { "clock", 5U } };
        return parseArray(cur, kMaxListSteps, [&]() noexcept {
            uint8_t idx                   = 0U;
            const ServiceManifestError rc = readEnumIndex(cur, kPledges, 10U, idx);
            if (rc == ServiceManifestError::Ok) {
                base.pledgeMask |= (1U << static_cast<unsigned int>(idx));
            }
            return rc;
        });
    }

    /// @brief Parse the bounded `unveil` array into `AppManifest::unveils`.
    /// @param cur Active cursor. @param base Target base manifest. @return `ServiceManifestError::Ok` on success.
    static constexpr ServiceManifestError parseUnveilArray(Cursor& cur, AppManifest& base) noexcept
    {
        return parseArray(cur, kMaxListSteps, [&]() noexcept {
            if (base.unveilCount >= kMaxManifestUnveils) {
                return ServiceManifestError::BoundsExceeded;
            }
            ManifestUnveilRule& rule      = base.unveils[base.unveilCount++];
            uint32_t seen                 = 0U;
            const ServiceManifestError rc = parseObject(cur, kMaxListSteps, false,
                [&](victorios::types::StringView k) noexcept { return applyUnveilField(cur, k, rule, seen); });
            return (rc != ServiceManifestError::Ok)
                ? rc
                : ((seen == 0x03U) ? ServiceManifestError::Ok : ServiceManifestError::MissingRequired);
        });
    }

    /// @brief Apply one field inside an `unveil` rule object.
    /// @param cur Active cursor. @param key Field name. @param rule Target rule. @param seen Required mask.
    /// @return `ServiceManifestError::Ok` on success.
    static constexpr ServiceManifestError applyUnveilField(
        Cursor& cur, victorios::types::StringView key, ManifestUnveilRule& rule, uint32_t& seen) noexcept
    {
        if (eq(key, "path", 4U)) {
            return claimBit(seen, 0x01U) ? readValidatedString(cur, rule.path, kMaxManifestPathLen, 1U, true)
                                         : ServiceManifestError::SyntaxError;
        }
        if (eq(key, "rights", 6U)) {
            return claimBit(seen, 0x02U) ? parseRightsMask(cur, rule.rightsMask) : ServiceManifestError::SyntaxError;
        }
        return ServiceManifestError::UnsupportedKeyword;
    }

    /// @brief Decode an `unveil` permissions string (`r`, `w`, `c`, `x`).
    /// @param cur Active cursor. @param mask Output bitmask. @return `ServiceManifestError::Ok` on success.
    static constexpr ServiceManifestError parseRightsMask(Cursor& cur, uint8_t& mask) noexcept
    {
        static constexpr char kRights[4] = { 'r', 'w', 'c', 'x' };
        char buf[8] {};
        size_t len                    = 0U;
        const ServiceManifestError rc = readString(cur, buf, sizeof(buf), len);
        if ((rc != ServiceManifestError::Ok) || (len == 0U) || (len > 4U)) {
            return (rc != ServiceManifestError::Ok) ? rc : ServiceManifestError::InvalidValue;
        }
        uint8_t bits = 0U;
        for (size_t i = 0U; i < len; ++i) {
            uint8_t hit = 0U;
            for (size_t k = 0U; k < 4U; ++k) {
                if (buf[i] == kRights[k]) {
                    hit = static_cast<uint8_t>(1U << static_cast<unsigned int>(k));
                }
            }
            if (hit == 0U) {
                return ServiceManifestError::InvalidValue;
            }
            bits = static_cast<uint8_t>(static_cast<unsigned int>(bits) | static_cast<unsigned int>(hit));
        }
        mask = bits;
        return ServiceManifestError::Ok;
    }

    /// @brief Parse the bounded `sockets` array into `AppManifest::sockets`.
    /// @param cur Active cursor. @param base Target base manifest. @return `ServiceManifestError::Ok` on success.
    static constexpr ServiceManifestError parseSocketArray(Cursor& cur, AppManifest& base) noexcept
    {
        return parseArray(cur, kMaxListSteps, [&]() noexcept {
            if (base.socketCount >= kMaxManifestSockets) {
                return ServiceManifestError::BoundsExceeded;
            }
            ManifestSocketRule& rule      = base.sockets[base.socketCount++];
            uint32_t seen                 = 0U;
            const ServiceManifestError rc = parseObject(cur, kMaxListSteps, false,
                [&](victorios::types::StringView k) noexcept { return applySocketField(cur, k, rule, seen); });
            return (rc != ServiceManifestError::Ok)
                ? rc
                : ((seen == 0x0FU) ? ServiceManifestError::Ok : ServiceManifestError::MissingRequired);
        });
    }

    /// @brief Apply one field inside a socket capability rule object.
    /// @param cur Active cursor. @param key Field name. @param rule Target rule. @param seen Required mask.
    /// @return `ServiceManifestError::Ok` on success.
    static constexpr ServiceManifestError applySocketField(
        Cursor& cur, victorios::types::StringView key, ManifestSocketRule& rule, uint32_t& seen) noexcept
    {
        static constexpr KeywordEntry kProtos[2] = { { "tcp", 3U }, { "udp", 3U } };
        static constexpr KeywordEntry kDirs[3]   = { { "inbound", 7U }, { "outbound", 8U }, { "loopback", 8U } };
        if (eq(key, "protocol", 8U)) {
            uint8_t idx = 0U;
            const ServiceManifestError rc
                = claimBit(seen, 0x01U) ? readEnumIndex(cur, kProtos, 2U, idx) : ServiceManifestError::SyntaxError;
            rule.protocol = static_cast<uint8_t>(idx + 1U);
            return rc;
        }
        if (eq(key, "direction", 9U)) {
            uint8_t idx = 0U;
            const ServiceManifestError rc
                = claimBit(seen, 0x02U) ? readEnumIndex(cur, kDirs, 3U, idx) : ServiceManifestError::SyntaxError;
            rule.direction = static_cast<uint8_t>(idx + 1U);
            return rc;
        }
        if (eq(key, "port", 4U)) {
            uint32_t port = 0U;
            const ServiceManifestError rc
                = claimBit(seen, 0x04U) ? readBoundedU32(cur, 1U, 65535U, port) : ServiceManifestError::SyntaxError;
            rule.port = static_cast<uint16_t>(port);
            return rc;
        }
        if (eq(key, "loopback_only", 13U)) {
            return claimBit(seen, 0x08U) ? readBool(cur, rule.loopbackOnly) : ServiceManifestError::SyntaxError;
        }
        return ServiceManifestError::UnsupportedKeyword;
    }

    /// @brief Claim one field bit and decode an enum keyword index into `outVal`.
    /// @tparam EnumT Target enum type.
    /// @tparam N Keyword table length.
    /// @param cur Active cursor. @param table Allowed tokens. @param seen Presence mask.
    /// @param bit Bit to claim. @param outVal Destination enum field. @return `ServiceManifestError::Ok` on success.
    template <typename EnumT, size_t N>
    static constexpr ServiceManifestError readClaimedEnum(
        Cursor& cur, const KeywordEntry (&table)[N], uint32_t& seen, uint32_t bit, EnumT& outVal) noexcept
    {
        if (!claimBit(seen, bit)) {
            return ServiceManifestError::SyntaxError;
        }
        uint8_t idx                   = 0U;
        const ServiceManifestError rc = readEnumIndex(cur, table, N, idx);
        outVal                        = static_cast<EnumT>(idx);
        return rc;
    }

    /// @brief Apply one enum or string metadata field inside `service`.
    /// @param cur Active cursor. @param key Field name. @param out Target manifest. @param seen Seen mask.
    /// @return `ServiceManifestError::Ok` on success.
    static constexpr ServiceManifestError applyServiceField(
        Cursor& cur, victorios::types::StringView key, ServiceManifest& out, uint32_t& seen) noexcept
    {
        static constexpr KeywordEntry kTiers[4]
            = { { "oneshot", 7U }, { "supervised", 10U }, { "standby", 7U }, { "voted", 5U } };
        static constexpr KeywordEntry kCrits[3] = { { "optional", 8U }, { "important", 9U }, { "critical", 8U } };
        static constexpr KeywordEntry kStrats[3]
            = { { "one_for_one", 11U }, { "one_for_all", 11U }, { "rest_for_one", 12U } };
        static constexpr KeywordEntry kReady[3] = { { "notify_fd", 9U }, { "socket_bind", 11U }, { "immediate", 9U } };
        static constexpr KeywordEntry kStdio[2] = { { "ring", 4U }, { "console", 7U } };
        if (eq(key, "supervisor", 10U)) {
            return claimBit(seen, 0x01U) ? readValidatedString(cur, out.supervisorName, kMaxManifestNameLen, 1U, false)
                                         : ServiceManifestError::SyntaxError;
        }
        if (eq(key, "tier", 4U)) {
            return readClaimedEnum(cur, kTiers, seen, 0x02U, out.tier);
        }
        if (eq(key, "criticality", 11U)) {
            return readClaimedEnum(cur, kCrits, seen, 0x04U, out.criticality);
        }
        if (eq(key, "strategy", 8U)) {
            return readClaimedEnum(cur, kStrats, seen, 0x08U, out.strategy);
        }
        if (eq(key, "readiness_mode", 14U)) {
            return readClaimedEnum(cur, kReady, seen, 0x10U, out.readinessMode);
        }
        if (eq(key, "stdio", 5U)) {
            return readClaimedEnum(cur, kStdio, seen, 0x20U, out.stdioMode);
        }
        return applyServiceNumericOrCapField(cur, key, out, seen);
    }

    /// @brief Apply numeric budget or capability array fields inside `service`.
    /// @param cur Active cursor. @param key Field name. @param out Target manifest. @param seen Seen mask.
    /// @return `ServiceManifestError::Ok` on success.
    static constexpr ServiceManifestError applyServiceNumericOrCapField(
        Cursor& cur, victorios::types::StringView key, ServiceManifest& out, uint32_t& seen) noexcept
    {
        if (eq(key, "readiness_timeout_ms", 20U)) {
            return claimBit(seen, 0x40U) ? readBoundedU32(cur, 100U, 60000U, out.readinessTimeoutMs)
                                         : ServiceManifestError::SyntaxError;
        }
        if (eq(key, "max_restarts", 12U)) {
            return claimBit(seen, 0x80U) ? readBoundedU32(cur, 0U, 16U, out.maxRestarts)
                                         : ServiceManifestError::SyntaxError;
        }
        if (eq(key, "base_backoff_ms", 15U)) {
            return claimBit(seen, 0x100U) ? readBoundedU32(cur, 50U, 30000U, out.baseBackoffMs)
                                          : ServiceManifestError::SyntaxError;
        }
        if (eq(key, "provides", 8U)) {
            return claimBit(seen, 0x200U) ? parseCapArray(cur, out.provides, kMaxServiceProvides, out.provideCount)
                                          : ServiceManifestError::SyntaxError;
        }
        if (eq(key, "requires", 8U)) {
            return claimBit(seen, 0x400U) ? parseCapArray(cur, out.requiredCaps, kMaxServiceRequires, out.requireCount)
                                          : ServiceManifestError::SyntaxError;
        }
        return ServiceManifestError::UnsupportedKeyword;
    }

    /// @brief Parse a bounded `provides` or `requires` capability array.
    /// @param cur Active cursor. @param dst Destination array. @param cap Capacity. @param outCount Entry count.
    /// @return `ServiceManifestError::Ok` on success.
    static constexpr ServiceManifestError parseCapArray(
        Cursor& cur, ServiceCapability* dst, size_t cap, size_t& outCount) noexcept
    {
        return parseArray(cur, kMaxListSteps, [&]() noexcept {
            if (outCount >= cap) {
                return ServiceManifestError::BoundsExceeded;
            }
            ServiceCapability& item       = dst[outCount++];
            uint32_t seen                 = 0U;
            const ServiceManifestError rc = parseObject(cur, kMaxListSteps, false,
                [&](victorios::types::StringView k) noexcept { return applyCapField(cur, k, item, seen); });
            return (rc != ServiceManifestError::Ok) ? rc : validateCapabilityFields(item, seen);
        });
    }

    /// @brief Apply one field inside a capability descriptor object.
    /// @param cur Active cursor. @param key Field name. @param cap Target capability. @param seen Presence mask.
    /// @return `ServiceManifestError::Ok` on success.
    static constexpr ServiceManifestError applyCapField(
        Cursor& cur, victorios::types::StringView key, ServiceCapability& cap, uint32_t& seen) noexcept
    {
        static constexpr KeywordEntry kKinds[5] = { { "tcp_socket", 10U }, { "udp_socket", 10U },
            { "unix_socket", 11U }, { "ipc_endpoint", 12U }, { "vfs_path", 8U } };
        if (eq(key, "kind", 4U)) {
            uint8_t idx = 0U;
            const ServiceManifestError rc
                = claimBit(seen, 0x01U) ? readEnumIndex(cur, kKinds, 5U, idx) : ServiceManifestError::SyntaxError;
            cap.kind = static_cast<ServiceCapKind>(idx);
            return rc;
        }
        if (eq(key, "name", 4U)) {
            return claimBit(seen, 0x02U) ? readValidatedString(cur, cap.name, kMaxServiceCapNameLen, 1U, false)
                                         : ServiceManifestError::SyntaxError;
        }
        if (eq(key, "path", 4U)) {
            return claimBit(seen, 0x04U) ? readValidatedString(cur, cap.path, kMaxManifestPathLen, 1U, true)
                                         : ServiceManifestError::SyntaxError;
        }
        if (eq(key, "port", 4U)) {
            uint32_t port = 0U;
            const ServiceManifestError rc
                = claimBit(seen, 0x08U) ? readBoundedU32(cur, 1U, 65535U, port) : ServiceManifestError::SyntaxError;
            cap.port = static_cast<uint16_t>(port);
            return rc;
        }
        if (eq(key, "loopback_only", 13U)) {
            return claimBit(seen, 0x10U) ? readBool(cur, cap.loopbackOnly) : ServiceManifestError::SyntaxError;
        }
        return ServiceManifestError::UnsupportedKeyword;
    }

    /// @brief Validate required fields for a parsed capability according to `cap.kind`.
    /// @param cap Candidate capability. @param seen Field presence bitmask. @return `ServiceManifestError::Ok` when
    /// valid.
    static constexpr ServiceManifestError validateCapabilityFields(const ServiceCapability& cap, uint32_t seen) noexcept
    {
        if ((seen & 0x01U) == 0U) {
            return ServiceManifestError::MissingRequired;
        }
        if ((cap.kind == ServiceCapKind::TcpSocket) || (cap.kind == ServiceCapKind::UdpSocket)) {
            return ((seen & 0x0AU) == 0x0AU) ? ServiceManifestError::Ok : ServiceManifestError::MissingRequired;
        }
        if ((cap.kind == ServiceCapKind::UnixSocket) || (cap.kind == ServiceCapKind::VfsPath)) {
            return ((seen & 0x04U) == 0x04U) ? ServiceManifestError::Ok : ServiceManifestError::MissingRequired;
        }
        return ((seen & 0x02U) == 0x02U) ? ServiceManifestError::Ok : ServiceManifestError::MissingRequired;
    }
};

} // namespace victorios::sys
