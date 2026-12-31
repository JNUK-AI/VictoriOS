#pragma once

#include "victorios/sys/SecurityPosture.hpp"
#include "victorios/types/Freestanding.hpp"

#include <stddef.h>
#include <stdint.h>

/// @brief Declarative application capability manifests constrained to thirteen Draft-07 keywords.
namespace victorios::sys {

/// @brief Maximum null-terminated application name byte capacity.
inline constexpr size_t kMaxManifestNameLen = 33U;
/// @brief Maximum null-terminated unveil path byte capacity.
inline constexpr size_t kMaxManifestPathLen = 129U;
/// @brief Maximum unveil subtree rules permitted inside one manifest.
inline constexpr size_t kMaxManifestUnveils = 16U;
/// @brief Maximum socket capability rules permitted inside one manifest.
inline constexpr size_t kMaxManifestSockets = 16U;

/// @brief Error codes returned when validating schemas or parsing manifests.
/// @satisfies VICTORIOS-POSTURE-002-01
enum class ManifestError : uint8_t {
    /// @brief Validation or parsing completed without error.
    Ok = 0U,
    /// @brief Input byte span was empty.
    EmptyInput = 1U,
    /// @brief Input `JSON` syntax was malformed.
    SyntaxError = 2U,
    /// @brief Schema used a keyword outside the thirteen allowed Draft-07 keywords.
    UnsupportedKeyword = 3U,
    /// @brief String, integer, or array exceeded static bounds.
    BoundsExceeded = 4U,
    /// @brief One or more required manifest fields were missing.
    MissingRequired = 5U,
    /// @brief A field value violated its allowed domain or format.
    InvalidValue = 6U
};

/// @brief Bitmask flags describing declared `pledge` promise groups.
/// @satisfies VICTORIOS-POSTURE-002-01
enum class ManifestPledgeFlag : uint32_t {
    /// @brief Standard input and output operations.
    Stdio = 1U << 0U,
    /// @brief Pure memory computation without external input or output.
    Compute = 1U << 1U,
    /// @brief Loopback (`127.0.0.1`) socket operations only.
    Loopback = 1U << 2U,
    /// @brief Outbound network client socket operations.
    NetClient = 1U << 3U,
    /// @brief Inbound network listener socket operations.
    NetServer = 1U << 4U,
    /// @brief Read-only filesystem access under unveiled paths.
    FsRead = 1U << 5U,
    /// @brief Write or create filesystem access under unveiled paths.
    FsWrite = 1U << 6U,
    /// @brief Process execution (`execve`) permission.
    Exec = 1U << 7U,
    /// @brief Inter-process communication (`IPC`) rendezvous permission.
    Ipc = 1U << 8U,
    /// @brief Monotonic and wall-clock time queries.
    Clock = 1U << 9U
};

/// @brief One declarative `unveil` subtree capability entry.
/// @satisfies VICTORIOS-POSTURE-002-01
struct ManifestUnveilRule {
    /// @brief Absolute canonical prefix path.
    char path[kMaxManifestPathLen] {};
    /// @brief Permission bitmask (`1=r`, `2=w`, `4=c`, `8=x`).
    uint8_t rightsMask { 0U };
};

/// @brief One declarative socket capability rule.
/// @satisfies VICTORIOS-POSTURE-002-01
struct ManifestSocketRule {
    /// @brief Transport protocol (`1=tcp`, `2=udp`).
    uint8_t protocol { 0U };
    /// @brief Traffic direction (`1=inbound`, `2=outbound`, `3=loopback`).
    uint8_t direction { 0U };
    /// @brief Allowed port number (`1..65535`).
    uint16_t port { 0U };
    /// @brief True when restricted strictly to `127.0.0.1` loopback.
    bool loopbackOnly { false };
};

/// @brief Parsed and bounded representation of a signed application `manifest.json`.
/// @satisfies VICTORIOS-POSTURE-002-01
struct AppManifest {
    /// @brief Logical program name (`1..32` characters).
    char name[kMaxManifestNameLen] {};
    /// @brief Manifest schema version (must equal `1`).
    uint32_t version { 0U };
    /// @brief Bitwise disjunction of `ManifestPledgeFlag` promises.
    uint32_t pledgeMask { 0U };
    /// @brief Bounded array of `unveil` subtree rules.
    ManifestUnveilRule unveils[kMaxManifestUnveils] {};
    /// @brief Number of valid entries in `unveils`.
    size_t unveilCount { 0U };
    /// @brief Bounded array of socket capability rules.
    ManifestSocketRule sockets[kMaxManifestSockets] {};
    /// @brief Number of valid entries in `sockets`.
    size_t socketCount { 0U };
};

/// @brief Zero-allocation iterative parser for restricted Draft-07 schemas and manifests.
/// @satisfies VICTORIOS-POSTURE-002-01
class AppManifestParser {
public:
    /// @brief Return true when `keyword` is one of the thirteen Herald Draft-07 keywords.
    /// @param keyword Candidate schema keyword string.
    /// @return True when permitted.
    static constexpr bool isAllowedSchemaKeyword(victorios::types::StringView keyword) noexcept
    {
        static constexpr KeywordEntry kAllowed[13] = { { "type", 4U }, { "properties", 10U }, { "required", 8U },
            { "additionalProperties", 20U }, { "items", 5U }, { "enum", 4U }, { "const", 5U }, { "minimum", 7U },
            { "maximum", 7U }, { "minLength", 9U }, { "maxLength", 9U }, { "minItems", 8U }, { "maxItems", 8U } };
        return findEntryIndex(keyword, kAllowed, 13U) >= 0;
    }

    /// @brief Iteratively scan a `JSON` schema and reject any disallowed Draft-07 keyword.
    /// @param schemaJson Raw UTF-8 `JSON` schema bytes.
    /// @return `ManifestError::Ok` when every schema keyword is allowed.
    static constexpr ManifestError validateSchemaKeywords(victorios::types::Span<const uint8_t> schemaJson) noexcept
    {
        if (schemaJson.empty()) {
            return ManifestError::EmptyInput;
        }
        Cursor cur { schemaJson, 0U };
        SchemaFrame stack[kMaxSchemaDepth] {};
        size_t top = 0U;
        if (!consumeChar(cur, '{')) {
            return ManifestError::SyntaxError;
        }
        stack[top++] = SchemaFrame { FrameKind::SchemaObject, true };
        for (size_t step = 0U; (top > 0U) && (step < 64U); ++step) {
            const ManifestError rc = stepSchemaFrame(cur, stack, top);
            if (rc != ManifestError::Ok) {
                return rc;
            }
        }
        if (top > 0U) {
            return ManifestError::BoundsExceeded;
        }
        skipWs(cur);
        return (cur.pos == cur.data.size()) ? ManifestError::Ok : ManifestError::SyntaxError;
    }

    /// @brief Parse a canonical `app_manifest.json` object into a bounded `AppManifest`.
    /// @param json Raw UTF-8 `JSON` manifest bytes.
    /// @param out Destination manifest populated on success.
    /// @return `ManifestError::Ok` on valid parse and invariant check.
    static constexpr ManifestError parseManifest(victorios::types::Span<const uint8_t> json, AppManifest& out) noexcept
    {
        if (json.empty()) {
            return ManifestError::EmptyInput;
        }
        Cursor cur { json, 0U };
        AppManifest candidate {};
        uint8_t seen            = 0U;
        const ManifestError err = parseTopObject(cur, candidate, seen);
        if (err != ManifestError::Ok) {
            return err;
        }
        skipWs(cur);
        if (cur.pos != cur.data.size()) {
            return ManifestError::SyntaxError;
        }
        if (seen != 0x1FU) {
            return ManifestError::MissingRequired;
        }
        const ManifestError validErr = validate(candidate);
        if (validErr == ManifestError::Ok) {
            out = candidate;
        }
        return validErr;
    }

    /// @brief Validate structural bounds and semantic invariants on a populated manifest.
    /// @param manifest Manifest to check.
    /// @return `ManifestError::Ok` when valid.
    static constexpr ManifestError validate(const AppManifest& manifest) noexcept
    {
        if ((manifest.name[0] == '\0') || (manifest.version != 1U) || (manifest.pledgeMask == 0U)) {
            return ManifestError::InvalidValue;
        }
        if ((manifest.unveilCount > kMaxManifestUnveils) || (manifest.socketCount > kMaxManifestSockets)) {
            return ManifestError::BoundsExceeded;
        }
        for (size_t i = 0U; i < manifest.unveilCount; ++i) {
            if ((manifest.unveils[i].path[0] != '/') || (manifest.unveils[i].rightsMask == 0U)) {
                return ManifestError::InvalidValue;
            }
        }
        for (size_t i = 0U; i < manifest.socketCount; ++i) {
            if (!isValidSocketRule(manifest.sockets[i])) {
                return ManifestError::InvalidValue;
            }
        }
        return ManifestError::Ok;
    }

private:
    /// @brief Bounded forward-only byte cursor over a `JSON` input span.
    /// @satisfies VICTORIOS-POSTURE-002-01
    struct Cursor {
        /// @brief Backing immutable input bytes.
        victorios::types::Span<const uint8_t> data {};
        /// @brief Current byte offset within `data`.
        size_t pos { 0U };
    };

    /// @brief Static literal-to-length table entry for keyword lookup.
    /// @satisfies VICTORIOS-POSTURE-002-01
    struct KeywordEntry {
        /// @brief Null-terminated ASCII keyword text.
        const char* text;
        /// @brief Byte length of `text`.
        size_t len;
    };

    /// @brief Iterative schema-scanner container frame kind.
    /// @satisfies VICTORIOS-POSTURE-002-01
    enum class FrameKind : uint8_t {
        /// @brief Schema object whose keys must belong to the thirteen Draft-07 keywords.
        SchemaObject = 0U,
        /// @brief `"properties"` map whose keys are field names and values are sub-schemas.
        PropertiesMap = 1U,
        /// @brief `JSON` array of primitive literals.
        ValueArray = 2U
    };

    /// @brief Explicit stack frame used by the non-recursive schema scanner.
    /// @satisfies VICTORIOS-POSTURE-002-01
    struct SchemaFrame {
        /// @brief Active container classification.
        FrameKind kind { FrameKind::SchemaObject };
        /// @brief True before reading the first container item.
        bool first { true };
    };

    /// @brief Maximum nesting depth permitted during iterative schema scanning.
    static constexpr size_t kMaxSchemaDepth = 8U;
    /// @brief Maximum sequential elements or fields scanned inside one `JSON` container.
    static constexpr size_t kMaxListSteps = 20U;

    /// @brief Look up `view` in a fixed literal table, returning its index or `-1`.
    /// @param view Candidate slice.
    /// @param table Literal table pointer.
    /// @param count Entry count in `table`.
    /// @return Zero-based index on match, or `-1`.
    static constexpr int findEntryIndex(
        victorios::types::StringView view, const KeywordEntry* table, size_t count) noexcept
    {
        for (size_t i = 0U; i < count; ++i) {
            if (eq(view, table[i].text, table[i].len)) {
                return static_cast<int>(i);
            }
        }
        return -1;
    }

    /// @brief Return true when a socket capability rule stays within valid domains.
    /// @param sock Socket rule to inspect.
    /// @return True when protocol, direction, port, and loopback flag are consistent.
    static constexpr bool isValidSocketRule(const ManifestSocketRule& sock) noexcept
    {
        const bool protoOk = (sock.protocol >= 1U) && (sock.protocol <= 2U);
        const bool dirOk   = (sock.direction >= 1U) && (sock.direction <= 3U);
        const bool loopOk  = (sock.direction != 3U) || sock.loopbackOnly;
        return protoOk && dirOk && (sock.port != 0U) && loopOk;
    }

    /// @brief Compare a string view against a fixed C-string literal.
    /// @param view Input string view.
    /// @param lit Null-terminated literal.
    /// @param len Byte length of `lit`.
    /// @return True on exact match.
    static constexpr bool eq(victorios::types::StringView view, const char* lit, size_t len) noexcept
    {
        if (view.size() != len) {
            return false;
        }
        for (size_t i = 0U; i < len; ++i) {
            if (view[i] != lit[i]) {
                return false;
            }
        }
        return true;
    }

    /// @brief Advance past ASCII `JSON` whitespace characters.
    /// @param cur Active cursor.
    static constexpr void skipWs(Cursor& cur) noexcept
    {
        for (size_t w = 0U; (cur.pos < cur.data.size()) && (w < 64U); ++w) {
            const uint8_t b = cur.data[cur.pos];
            if ((b == ' ') || (b == '\t') || (b == '\n') || (b == '\r')) {
                ++cur.pos;
            } else {
                break;
            }
        }
    }

    /// @brief Consume one expected ASCII byte after skipping whitespace.
    /// @param cur Active cursor.
    /// @param expected Character required next.
    /// @return True when consumed.
    static constexpr bool consumeChar(Cursor& cur, char expected) noexcept
    {
        skipWs(cur);
        if ((cur.pos >= cur.data.size()) || (cur.data[cur.pos] != static_cast<uint8_t>(expected))) {
            return false;
        }
        ++cur.pos;
        return true;
    }

    /// @brief Read a simple unescaped `JSON` string token into `buf`.
    /// @param cur Active cursor positioned at opening quote.
    /// @param buf Output buffer.
    /// @param cap Output buffer byte capacity including trailing zero byte.
    /// @param outLen Written string length excluding trailing zero byte.
    /// @return `ManifestError::Ok` on success.
    static constexpr ManifestError readString(Cursor& cur, char* buf, size_t cap, size_t& outLen) noexcept
    {
        if (!consumeChar(cur, '"')) {
            return ManifestError::SyntaxError;
        }
        for (size_t len = 0U; (len < cap) && (cur.pos < cur.data.size()); ++len) {
            const uint8_t ch = cur.data[cur.pos++];
            if (ch == '"') {
                buf[len] = '\0';
                outLen   = len;
                return ManifestError::Ok;
            }
            if ((ch < 0x20U) || (ch == '\\')) {
                return ManifestError::SyntaxError;
            }
            if ((len + 1U) >= cap) {
                return ManifestError::BoundsExceeded;
            }
            buf[len] = static_cast<char>(ch);
        }
        return ManifestError::SyntaxError;
    }

    /// @brief Read an object member key and trailing colon.
    /// @param cur Active cursor. @param buf Key buffer. @param cap Key capacity. @param outLen Written length. @return
    /// `ManifestError::Ok` on success.
    static constexpr ManifestError readKeyColon(Cursor& cur, char* buf, size_t cap, size_t& outLen) noexcept
    {
        const ManifestError rc = readString(cur, buf, cap, outLen);
        return (rc != ManifestError::Ok) ? rc
                                         : (consumeChar(cur, ':') ? ManifestError::Ok : ManifestError::SyntaxError);
    }

    /// @brief Read an unsigned 32-bit `JSON` integer token.
    /// @param cur Active cursor. @param out Parsed value on success. @return `ManifestError::Ok` on success.
    static constexpr ManifestError readU32(Cursor& cur, uint32_t& out) noexcept
    {
        skipWs(cur);
        uint64_t acc = 0ULL;
        size_t count = 0U;
        for (size_t d = 0U; (d < 10U) && (cur.pos < cur.data.size()); ++d) {
            const uint8_t ch = cur.data[cur.pos];
            if ((ch < '0') || (ch > '9')) {
                break;
            }
            const uint64_t digit = static_cast<uint64_t>(ch - '0');
            if (acc > ((0xFFFFFFFFULL - digit) / 10ULL)) {
                return ManifestError::BoundsExceeded;
            }
            acc = (acc * 10ULL) + digit;
            ++cur.pos;
            ++count;
        }
        if (count == 0U) {
            return ManifestError::SyntaxError;
        }
        out = static_cast<uint32_t>(acc);
        return ManifestError::Ok;
    }

    /// @brief Read a `JSON` boolean literal (`true` or `false`).
    /// @param cur Active cursor.
    /// @param out Parsed boolean on success.
    /// @return `ManifestError::Ok` on success.
    static constexpr ManifestError readBool(Cursor& cur, bool& out) noexcept
    {
        skipWs(cur);
        const size_t rem = cur.data.size() - cur.pos;
        const char* ptr  = static_cast<const char*>(static_cast<const void*>(cur.data.data() + cur.pos));
        if ((rem >= 4U) && eq(victorios::types::StringView(ptr, 4U), "true", 4U)) {
            cur.pos += 4U;
            out = true;
            return ManifestError::Ok;
        }
        if ((rem >= 5U) && eq(victorios::types::StringView(ptr, 5U), "false", 5U)) {
            cur.pos += 5U;
            out = false;
            return ManifestError::Ok;
        }
        return ManifestError::SyntaxError;
    }

    /// @brief Parse one enum string token into a 1-based byte code using `table`.
    /// @param cur Active cursor after `:`.
    /// @param table Allowed enum strings.
    /// @param count Number of entries in `table`.
    /// @param out 1-based matched code.
    /// @return `ManifestError::Ok` on success.
    static constexpr ManifestError readEnumCode(
        Cursor& cur, const KeywordEntry* table, size_t count, uint8_t& out) noexcept
    {
        char val[16] {};
        size_t len             = 0U;
        const ManifestError rc = readString(cur, val, sizeof(val), len);
        if (rc != ManifestError::Ok) {
            return rc;
        }
        const int idx = findEntryIndex(victorios::types::StringView(val, len), table, count);
        if (idx < 0) {
            return ManifestError::InvalidValue;
        }
        out = static_cast<uint8_t>(static_cast<unsigned int>(idx) + 1U);
        return ManifestError::Ok;
    }

    /// @brief Advance the iterative schema scanner by one token step.
    /// @param cur Active cursor.
    /// @param stack Bounded frame stack.
    /// @param top Active frame count (`>= 1`).
    /// @return `ManifestError::Ok` on valid progress.
    static constexpr ManifestError stepSchemaFrame(Cursor& cur, SchemaFrame* stack, size_t& top) noexcept
    {
        SchemaFrame& frame = stack[top - 1U];
        const char closer  = (frame.kind == FrameKind::ValueArray) ? ']' : '}';
        if (consumeChar(cur, closer)) {
            --top;
            return ManifestError::Ok;
        }
        if (!frame.first && !consumeChar(cur, ',')) {
            return ManifestError::SyntaxError;
        }
        frame.first = false;
        if (frame.kind == FrameKind::ValueArray) {
            return pushOrSkipValue(cur, stack, top, false);
        }
        char keyBuf[64] {};
        size_t keyLen           = 0U;
        const ManifestError krc = readKeyColon(cur, keyBuf, sizeof(keyBuf), keyLen);
        if (krc != ManifestError::Ok) {
            return krc;
        }
        const victorios::types::StringView key(keyBuf, keyLen);
        if ((frame.kind == FrameKind::SchemaObject) && !isAllowedSchemaKeyword(key)) {
            return ManifestError::UnsupportedKeyword;
        }
        return pushOrSkipValue(cur, stack, top, (frame.kind == FrameKind::SchemaObject) && eq(key, "properties", 10U));
    }

    /// @brief Push a nested container frame or skip a primitive literal in the schema scanner.
    /// @param cur Active cursor positioned at the value.
    /// @param stack Bounded frame stack.
    /// @param top Active frame count.
    /// @param isProps True when scanning the value of a `"properties"` keyword.
    /// @return `ManifestError::Ok` on success.
    static constexpr ManifestError pushOrSkipValue(Cursor& cur, SchemaFrame* stack, size_t& top, bool isProps) noexcept
    {
        skipWs(cur);
        if (cur.pos >= cur.data.size()) {
            return ManifestError::SyntaxError;
        }
        const uint8_t ch = cur.data[cur.pos];
        if ((ch == '{') || (ch == '[')) {
            if (top >= kMaxSchemaDepth) {
                return ManifestError::BoundsExceeded;
            }
            ++cur.pos;
            const FrameKind kind
                = (ch == '[') ? FrameKind::ValueArray : (isProps ? FrameKind::PropertiesMap : FrameKind::SchemaObject);
            stack[top++] = SchemaFrame { kind, true };
            return ManifestError::Ok;
        }
        if (ch == '"') {
            char tmp[128] {};
            size_t len = 0U;
            return readString(cur, tmp, sizeof(tmp), len);
        }
        if ((ch == 't') || (ch == 'f')) {
            bool b = false;
            return readBool(cur, b);
        }
        if ((ch >= '0') && (ch <= '9')) {
            uint32_t v = 0U;
            return readU32(cur, v);
        }
        return ManifestError::SyntaxError;
    }

    /// @brief Check whether a list ended (`1`), continues with comma (`0`), or failed (`-1`).
    /// @param cur Active cursor.
    /// @param closeChar Closing delimiter (`}` or `]`).
    /// @return `1` on close, `0` on comma, or `-1` on syntax error.
    static constexpr int closeOrComma(Cursor& cur, char closeChar) noexcept
    {
        return consumeChar(cur, closeChar) ? 1 : (consumeChar(cur, ',') ? 0 : -1);
    }

    /// @brief Parse the top-level object of `app_manifest.json` iteratively.
    /// @param cur Active cursor at `{`.
    /// @param out Candidate manifest.
    /// @param seen Required-field bitmask.
    /// @return `ManifestError::Ok` on success.
    static constexpr ManifestError parseTopObject(Cursor& cur, AppManifest& out, uint8_t& seen) noexcept
    {
        if (!consumeChar(cur, '{')) {
            return ManifestError::SyntaxError;
        }
        if (consumeChar(cur, '}')) {
            return ManifestError::Ok;
        }
        for (size_t step = 0U; step < kMaxListSteps; ++step) {
            const ManifestError rc = parseManifestEntry(cur, out, seen);
            if (rc != ManifestError::Ok) {
                return rc;
            }
            const int sep = closeOrComma(cur, '}');
            if (sep != 0) {
                return (sep > 0) ? ManifestError::Ok : ManifestError::SyntaxError;
            }
        }
        return ManifestError::BoundsExceeded;
    }

    /// @brief Parse one top-level key-value entry in `app_manifest.json`.
    /// @param cur Active cursor.
    /// @param out Candidate manifest.
    /// @param seen Required-field bitmask.
    /// @return `ManifestError::Ok` on success.
    static constexpr ManifestError parseManifestEntry(Cursor& cur, AppManifest& out, uint8_t& seen) noexcept
    {
        char keyBuf[32] {};
        size_t keyLen           = 0U;
        const ManifestError krc = readKeyColon(cur, keyBuf, sizeof(keyBuf), keyLen);
        if (krc != ManifestError::Ok) {
            return krc;
        }
        const victorios::types::StringView key(keyBuf, keyLen);
        if (eq(key, "name", 4U)) {
            seen |= 0x01U;
            size_t len = 0U;
            return readString(cur, out.name, kMaxManifestNameLen, len);
        }
        if (eq(key, "version", 7U)) {
            seen |= 0x02U;
            return readU32(cur, out.version);
        }
        if (eq(key, "pledge", 6U)) {
            seen |= 0x04U;
            return parsePledgeArray(cur, out.pledgeMask);
        }
        if (eq(key, "unveil", 6U)) {
            seen |= 0x08U;
            return parseUnveilArray(cur, out);
        }
        if (eq(key, "sockets", 7U)) {
            seen |= 0x10U;
            return parseSocketArray(cur, out);
        }
        return ManifestError::UnsupportedKeyword;
    }

    /// @brief Parse the `pledge` string array into a bitmask.
    /// @param cur Active cursor at `[`.
    /// @param mask Output bitmask updated with recognised promise bits.
    /// @return `ManifestError::Ok` on success.
    static constexpr ManifestError parsePledgeArray(Cursor& cur, uint32_t& mask) noexcept
    {
        static constexpr KeywordEntry kNames[10]
            = { { "stdio", 5U }, { "compute", 7U }, { "loopback", 8U }, { "net_client", 10U }, { "net_server", 10U },
                  { "fs_read", 7U }, { "fs_write", 8U }, { "exec", 4U }, { "ipc", 3U }, { "clock", 5U } };
        if (!consumeChar(cur, '[')) {
            return ManifestError::SyntaxError;
        }
        size_t count = 0U;
        for (size_t step = 0U; step < kMaxListSteps; ++step) {
            char tok[24] {};
            size_t len             = 0U;
            const ManifestError rc = readString(cur, tok, sizeof(tok), len);
            if (rc != ManifestError::Ok) {
                return rc;
            }
            const int idx = findEntryIndex(victorios::types::StringView(tok, len), kNames, 10U);
            if ((idx < 0) || (count >= 16U)) {
                return (idx < 0) ? ManifestError::InvalidValue : ManifestError::BoundsExceeded;
            }
            mask |= (1U << static_cast<uint32_t>(idx));
            ++count;
            const int sep = closeOrComma(cur, ']');
            if (sep != 0) {
                return (sep > 0) ? ManifestError::Ok : ManifestError::SyntaxError;
            }
        }
        return ManifestError::BoundsExceeded;
    }

    /// @brief Parse the bounded `unveil` object array.
    /// @param cur Active cursor. @param out Candidate manifest. @return `ManifestError::Ok` on success.
    static constexpr ManifestError parseUnveilArray(Cursor& cur, AppManifest& out) noexcept
    {
        if (!consumeChar(cur, '[')) {
            return ManifestError::SyntaxError;
        }
        if (consumeChar(cur, ']')) {
            return ManifestError::Ok;
        }
        for (size_t step = 0U; step < kMaxListSteps; ++step) {
            if (out.unveilCount >= kMaxManifestUnveils) {
                return ManifestError::BoundsExceeded;
            }
            const ManifestError rc = parseOneUnveil(cur, out.unveils[out.unveilCount++]);
            if (rc != ManifestError::Ok) {
                return rc;
            }
            const int sep = closeOrComma(cur, ']');
            if (sep != 0) {
                return (sep > 0) ? ManifestError::Ok : ManifestError::SyntaxError;
            }
        }
        return ManifestError::BoundsExceeded;
    }

    /// @brief Parse one `unveil` object with required `path` and `rights` fields.
    /// @param cur Active cursor. @param rule Destination rule. @return `ManifestError::Ok` on success.
    static constexpr ManifestError parseOneUnveil(Cursor& cur, ManifestUnveilRule& rule) noexcept
    {
        if (!consumeChar(cur, '{')) {
            return ManifestError::SyntaxError;
        }
        uint8_t seen = 0U;
        for (size_t step = 0U; step < kMaxListSteps; ++step) {
            char key[16] {};
            size_t klen            = 0U;
            const ManifestError kr = readKeyColon(cur, key, sizeof(key), klen);
            if (kr != ManifestError::Ok) {
                return kr;
            }
            const victorios::types::StringView kv(key, klen);
            ManifestError fr = ManifestError::UnsupportedKeyword;
            if (eq(kv, "path", 4U)) {
                size_t plen = 0U;
                seen |= 0x01U;
                fr = readString(cur, rule.path, kMaxManifestPathLen, plen);
            } else if (eq(kv, "rights", 6U)) {
                seen |= 0x02U;
                fr = parseRightsString(cur, rule.rightsMask);
            } else {
                return ManifestError::UnsupportedKeyword;
            }
            if (fr != ManifestError::Ok) {
                return fr;
            }
            const int sep = closeOrComma(cur, '}');
            if (sep != 0) {
                return (sep < 0) ? ManifestError::SyntaxError
                                 : ((seen == 0x03U) ? ManifestError::Ok : ManifestError::MissingRequired);
            }
        }
        return ManifestError::BoundsExceeded;
    }

    /// @brief Parse an `unveil` rights string composed of `r`, `w`, `c`, or `x`.
    /// @param cur Active cursor. @param mask Output rights mask. @return `ManifestError::Ok` on success.
    static constexpr ManifestError parseRightsString(Cursor& cur, uint8_t& mask) noexcept
    {
        static constexpr char kRights[5] = "rwcx";
        char buf[8] {};
        size_t len             = 0U;
        const ManifestError rc = readString(cur, buf, sizeof(buf), len);
        if ((rc != ManifestError::Ok) || (len == 0U) || (len > 4U)) {
            return (rc != ManifestError::Ok) ? rc : ManifestError::InvalidValue;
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
                return ManifestError::InvalidValue;
            }
            bits = static_cast<uint8_t>(static_cast<unsigned int>(bits) | static_cast<unsigned int>(hit));
        }
        mask = bits;
        return ManifestError::Ok;
    }

    /// @brief Parse the bounded `sockets` object array.
    /// @param cur Active cursor. @param out Candidate manifest. @return `ManifestError::Ok` on success.
    static constexpr ManifestError parseSocketArray(Cursor& cur, AppManifest& out) noexcept
    {
        if (!consumeChar(cur, '[')) {
            return ManifestError::SyntaxError;
        }
        if (consumeChar(cur, ']')) {
            return ManifestError::Ok;
        }
        for (size_t step = 0U; step < kMaxListSteps; ++step) {
            if (out.socketCount >= kMaxManifestSockets) {
                return ManifestError::BoundsExceeded;
            }
            const ManifestError rc = parseOneSocket(cur, out.sockets[out.socketCount++]);
            if (rc != ManifestError::Ok) {
                return rc;
            }
            const int sep = closeOrComma(cur, ']');
            if (sep != 0) {
                return (sep > 0) ? ManifestError::Ok : ManifestError::SyntaxError;
            }
        }
        return ManifestError::BoundsExceeded;
    }

    /// @brief Parse one socket capability rule object.
    /// @param cur Active cursor. @param rule Destination socket rule. @return `ManifestError::Ok` on success.
    static constexpr ManifestError parseOneSocket(Cursor& cur, ManifestSocketRule& rule) noexcept
    {
        if (!consumeChar(cur, '{')) {
            return ManifestError::SyntaxError;
        }
        uint8_t seen = 0U;
        for (size_t step = 0U; step < kMaxListSteps; ++step) {
            char key[24] {};
            size_t klen            = 0U;
            const ManifestError kr = readKeyColon(cur, key, sizeof(key), klen);
            const ManifestError fr = (kr == ManifestError::Ok)
                ? applySocketField(cur, victorios::types::StringView(key, klen), rule, seen)
                : kr;
            if (fr != ManifestError::Ok) {
                return fr;
            }
            const int sep = closeOrComma(cur, '}');
            if (sep != 0) {
                return (sep < 0) ? ManifestError::SyntaxError
                                 : ((seen == 0x0FU) ? ManifestError::Ok : ManifestError::MissingRequired);
            }
        }
        return ManifestError::BoundsExceeded;
    }

    /// @brief Apply one field inside a socket capability rule object.
    /// @param cur Active cursor after `:`.
    /// @param key Field name.
    /// @param rule Destination socket rule.
    /// @param seen Required-field bitmask.
    /// @return `ManifestError::Ok` on success.
    static constexpr ManifestError applySocketField(
        Cursor& cur, victorios::types::StringView key, ManifestSocketRule& rule, uint8_t& seen) noexcept
    {
        static constexpr KeywordEntry kProtos[2] = { { "tcp", 3U }, { "udp", 3U } };
        static constexpr KeywordEntry kDirs[3]   = { { "inbound", 7U }, { "outbound", 8U }, { "loopback", 8U } };
        if (eq(key, "protocol", 8U)) {
            seen |= 0x01U;
            return readEnumCode(cur, kProtos, 2U, rule.protocol);
        }
        if (eq(key, "direction", 9U)) {
            seen |= 0x02U;
            return readEnumCode(cur, kDirs, 3U, rule.direction);
        }
        if (eq(key, "port", 4U)) {
            uint32_t port          = 0U;
            const ManifestError rc = readU32(cur, port);
            if ((rc != ManifestError::Ok) || (port == 0U) || (port > 65535U)) {
                return (rc != ManifestError::Ok) ? rc : ManifestError::BoundsExceeded;
            }
            seen |= 0x04U;
            rule.port = static_cast<uint16_t>(port);
            return ManifestError::Ok;
        }
        if (eq(key, "loopback_only", 13U)) {
            seen |= 0x08U;
            return readBool(cur, rule.loopbackOnly);
        }
        return ManifestError::UnsupportedKeyword;
    }
};

} // namespace victorios::sys
