#pragma once

#include "victorios/types/Freestanding.hpp"

#include <stddef.h>
#include <stdint.h>

#ifndef VICTORIOS_EDAC_ENABLE
/// @brief Build-time switch enabling the software `EDAC` subsystem.
#define VICTORIOS_EDAC_ENABLE 1
#endif

#ifndef VICTORIOS_EDAC_ALLOW_STRICT_TRAP
/// @brief Build-time switch permitting per-instruction `strict_trap` enforcement.
#define VICTORIOS_EDAC_ALLOW_STRICT_TRAP 1
#endif

#ifndef VICTORIOS_EDAC_ALLOW_REPLICA
/// @brief Build-time switch permitting dual-frame `replica_crc` protection.
#define VICTORIOS_EDAC_ALLOW_REPLICA 1
#endif

#ifndef VICTORIOS_EDAC_ALLOW_BOOT_SCREEN
/// @brief Build-time switch permitting boot-time `DRAM` pattern screening.
#define VICTORIOS_EDAC_ALLOW_BOOT_SCREEN 1
#endif

#ifndef VICTORIOS_EDAC_FAULT_INJECT
/// @brief Build-time switch permitting the boot-time `EDAC` fault-injection self-test.
#define VICTORIOS_EDAC_FAULT_INJECT 1
#endif

namespace victorios::mm {

/// @brief Maximum byte size accepted for `/etc/edac.conf`.
inline constexpr size_t kEdacMaxConfigBytes = 4096U;

/// @brief Maximum line count parsed from `/etc/edac.conf`.
inline constexpr size_t kEdacMaxConfigLines = 128U;

/// @brief Maximum per-program policy overrides stored inside `EdacRuntimeConfig`.
inline constexpr size_t kEdacMaxProgramOverrides = 8U;

/// @brief Maximum path length including null terminator for a program override rule.
inline constexpr size_t kEdacMaxOverridePathLen = 48U;

/// @brief Maximum static bad-frame ranges imported from `/etc/edac.conf`.
inline constexpr size_t kEdacMaxBadFrameRanges = 16U;

/// @brief Maximum pages scrubbed per timer tick.
inline constexpr uint32_t kEdacMaxScrubPerTick = 64U;

/// @brief Maximum free frames screened during boot `DRAM` testing.
inline constexpr uint32_t kEdacMaxBootScreenFrames = 65536U;

/// @brief Selectable software `EDAC` error-code strength per domain.
/// @satisfies VICTORIOS-EDAC-002-01
enum class EdacCodec : uint8_t {
    /// @brief Software `EDAC` disabled for the domain.
    Off = 0U,
    /// @brief Fast 32-bit Castagnoli `CRC32C` detection per 4 kB page.
    Crc32c = 1U,
    /// @brief Extended Hamming `(72,64)` single-error correction and double-error detection.
    SecDed64 = 2U,
    /// @brief Dual-frame replica paired with `CRC32C` for multi-bit burst correction.
    ReplicaCrc = 3U
};

/// @brief Selectable interception granularity per domain.
/// @satisfies VICTORIOS-EDAC-002-01
enum class EdacEnforce : uint8_t {
    /// @brief Protect immutable read-only pages with periodic background scrubbing.
    ScrubRo = 0U,
    /// @brief Seal cold writable pages read-only and verify on next write fault.
    ColdSeal = 1U,
    /// @brief Trap every Ring-3 instruction via non-present seal and single-step debug trap.
    StrictTrap = 2U
};

/// @brief Policy action applied when an uncorrectable memory error occurs.
/// @satisfies VICTORIOS-EDAC-002-01
enum class EdacUePolicy : uint8_t {
    /// @brief Record telemetry, log the event, and keep executing.
    Log = 0U,
    /// @brief Deliver `SIGBUS` to the owning Ring-3 process.
    SigBus = 1U,
    /// @brief Halt immediately with a fatal kernel panic message.
    Panic = 2U
};

/// @brief Boot-time `DRAM` screening intensity.
/// @satisfies VICTORIOS-EDAC-002-01
enum class EdacBootScreen : uint8_t {
    /// @brief Skip boot-time `DRAM` pattern testing.
    Off = 0U,
    /// @brief Run checkerboard pattern screening with `CLFLUSH`.
    Quick = 1U,
    /// @brief Run full checkerboard and walking-bit march screening with `CLFLUSH`.
    MarchClflush = 2U
};

/// @brief Logical privilege and workload domain for policy selection.
/// @satisfies VICTORIOS-EDAC-002-01
enum class EdacDomain : uint8_t {
    /// @brief Ring-0 microkernel domain.
    Kernel = 0U,
    /// @brief Protected Ring-3 system server domain.
    Servers = 1U,
    /// @brief Standard Ring-3 userspace program domain.
    Userspace = 2U
};

/// @brief Compile-time capability ceilings derived from CMake configuration flags.
/// @satisfies VICTORIOS-EDAC-002-01
struct EdacBuildCaps {
    /// @brief True when software `EDAC` is compiled in.
    bool enableEdac { true };
    /// @brief True when `strict_trap` per-instruction enforcement is permitted.
    bool allowStrictTrap { true };
    /// @brief True when `replica_crc` dual-frame protection is permitted.
    bool allowReplica { true };
    /// @brief True when boot-time `DRAM` pattern screening is permitted.
    bool allowBootScreen { true };
    /// @brief True when the boot fault-injection self-test is permitted.
    bool allowFaultInject { true };
};

/// @brief Return compile-time `EDAC` build capability flags from CMake macros.
/// @return Populated `EdacBuildCaps` matching current preprocessor definitions.
/// @satisfies VICTORIOS-EDAC-002-04
constexpr EdacBuildCaps defaultBuildCaps() noexcept
{
    return EdacBuildCaps {
        .enableEdac       = VICTORIOS_EDAC_ENABLE != 0,
        .allowStrictTrap  = VICTORIOS_EDAC_ALLOW_STRICT_TRAP != 0,
        .allowReplica     = VICTORIOS_EDAC_ALLOW_REPLICA != 0,
        .allowBootScreen  = VICTORIOS_EDAC_ALLOW_BOOT_SCREEN != 0,
        .allowFaultInject = VICTORIOS_EDAC_FAULT_INJECT != 0,
    };
}

/// @brief Resolved `EDAC` protection policy assigned to one domain or program override.
/// @satisfies VICTORIOS-EDAC-002-04
struct EdacDomainPolicy {
    /// @brief Active error-code codec tier.
    EdacCodec codec { EdacCodec::Off };
    /// @brief Active interception granularity mode.
    EdacEnforce enforce { EdacEnforce::ScrubRo };
    /// @brief Action taken on uncorrectable error detection.
    EdacUePolicy onUe { EdacUePolicy::SigBus };
    /// @brief Correctable-error count triggering live frame migration and quarantine.
    uint32_t ceThreshold { 1U };
    /// @brief True when scrub checks flush CPU cache lines before reading `DRAM`.
    bool clflush { true };
};

/// @brief Per-program policy override matched by exact executable path.
/// @satisfies VICTORIOS-EDAC-002-04
struct EdacProgramOverride {
    /// @brief True when this override entry is active.
    bool active { false };
    /// @brief Null-terminated executable path such as `/bin/critical`.
    char path[kEdacMaxOverridePathLen] {};
    /// @brief Policy override applied to matching executables.
    EdacDomainPolicy policy {};
};

/// @brief Static physical bad-frame range imported from `/etc/edac.conf`.
/// @satisfies VICTORIOS-EDAC-002-04
struct EdacBadFrameRange {
    /// @brief Inclusive starting physical byte address.
    uint64_t startPhys { 0ULL };
    /// @brief Exclusive ending physical byte address strictly greater than `startPhys`.
    uint64_t endPhys { 0ULL };
};

/// @brief Complete runtime `EDAC` configuration resolved from build caps and `/etc/edac.conf`.
/// @satisfies VICTORIOS-EDAC-002-04
struct EdacRuntimeConfig {
    /// @brief Boot-time `DRAM` screening mode.
    EdacBootScreen bootScreen { EdacBootScreen::Off };
    /// @brief Maximum free frames tested during boot screening.
    uint32_t bootScreenMaxFrames { 64U };
    /// @brief Maximum tracked pages checked per timer tick.
    uint32_t scrubPagesPerTick { 16U };
    /// @brief True when periodic scrubbing flushes CPU caches before verification.
    bool scrubClflush { true };
    /// @brief True when the boot fault-injection self-test executes.
    bool faultInjectSelfTest { false };
    /// @brief Per-domain default policies indexed by `EdacDomain`.
    EdacDomainPolicy domains[3] {};
    /// @brief Fixed table of per-program policy overrides.
    EdacProgramOverride overrides[kEdacMaxProgramOverrides] {};
    /// @brief Number of populated entries in `overrides`.
    size_t overrideCount { 0U };
    /// @brief Fixed table of static bad-frame quarantine ranges.
    EdacBadFrameRange badRanges[kEdacMaxBadFrameRanges] {};
    /// @brief Number of populated entries in `badRanges`.
    size_t badRangeCount { 0U };
};

/// @brief Bounded freestanding parser and policy resolver for `/etc/edac.conf`.
/// @satisfies VICTORIOS-EDAC-002-04
class EdacConfigParser {
public:
    /// @brief Clamp a domain policy against build-time ceilings and domain safety rules.
    /// @param policy Candidate policy modified in place.
    /// @param domain Owning domain (`Kernel` forbids `StrictTrap`).
    /// @param caps Active compile-time capability ceilings.
    static constexpr void clampPolicy(EdacDomainPolicy& policy, EdacDomain domain, const EdacBuildCaps& caps) noexcept
    {
        if (!caps.enableEdac) {
            policy.codec   = EdacCodec::Off;
            policy.enforce = EdacEnforce::ScrubRo;
            return;
        }
        if ((policy.codec == EdacCodec::ReplicaCrc) && !caps.allowReplica)
            policy.codec = EdacCodec::SecDed64;
        if ((policy.enforce == EdacEnforce::StrictTrap) && !caps.allowStrictTrap)
            policy.enforce = EdacEnforce::ColdSeal;
        if ((domain == EdacDomain::Kernel) && (policy.enforce == EdacEnforce::StrictTrap))
            policy.enforce = EdacEnforce::ScrubRo;
        if (policy.ceThreshold == 0U)
            policy.ceThreshold = 1U;
    }

    /// @brief Construct the default `EDAC` runtime configuration clamped to `caps`.
    /// @param caps Compile-time capability ceilings.
    /// @return Clamped default `EdacRuntimeConfig`.
    static constexpr EdacRuntimeConfig defaultConfig(const EdacBuildCaps& caps) noexcept
    {
        EdacRuntimeConfig cfg {};
        const bool screenOn     = caps.enableEdac && caps.allowBootScreen;
        cfg.bootScreen          = screenOn ? EdacBootScreen::Quick : EdacBootScreen::Off;
        cfg.bootScreenMaxFrames = screenOn ? 64U : 0U;
        cfg.scrubPagesPerTick   = caps.enableEdac ? 16U : 0U;
        cfg.scrubClflush        = true;
        cfg.faultInjectSelfTest = caps.enableEdac && caps.allowFaultInject;

        cfg.domains[0] = EdacDomainPolicy { EdacCodec::SecDed64, EdacEnforce::ScrubRo, EdacUePolicy::Panic, 1U, true };
        cfg.domains[1]
            = EdacDomainPolicy { EdacCodec::SecDed64, EdacEnforce::ColdSeal, EdacUePolicy::SigBus, 1U, true };
        cfg.domains[2] = EdacDomainPolicy { EdacCodec::Crc32c, EdacEnforce::ScrubRo, EdacUePolicy::SigBus, 2U, true };
        clampPolicy(cfg.domains[0], EdacDomain::Kernel, caps);
        clampPolicy(cfg.domains[1], EdacDomain::Servers, caps);
        clampPolicy(cfg.domains[2], EdacDomain::Userspace, caps);
        return cfg;
    }

    /// @brief Parse `/etc/edac.conf` text into `outCfg`, clamping to `caps`.
    /// @param text Raw configuration file bytes.
    /// @param caps Compile-time capability ceilings.
    /// @param outCfg Output configuration; reset to defaults on failure.
    /// @return True when every non-comment line parsed cleanly, else false.
    static constexpr bool parse(
        victorios::types::Span<const uint8_t> text, const EdacBuildCaps& caps, EdacRuntimeConfig& outCfg) noexcept
    {
        outCfg = defaultConfig(caps);
        if (text.size() > kEdacMaxConfigBytes)
            return false;
        size_t pos   = 0U;
        size_t lines = 0U;
        while (pos < text.size()) {
            if (lines >= kEdacMaxConfigLines) {
                outCfg = defaultConfig(caps);
                return false;
            }
            ++lines;
            const size_t lineStart = pos;
            while ((pos < text.size()) && (text[pos] != '\n'))
                ++pos;
            const size_t lineEnd = pos;
            if (pos < text.size())
                ++pos;
            if (!parseLine(text, lineStart, lineEnd, caps, outCfg)) {
                outCfg = defaultConfig(caps);
                return false;
            }
        }
        return true;
    }

    /// @brief Resolve the active policy for a domain and optional executable path.
    /// @param cfg Active runtime configuration.
    /// @param domain Default domain classification.
    /// @param programPath Optional executable path checked against overrides.
    /// @return Matching override policy, or the domain default policy.
    static constexpr EdacDomainPolicy resolvePolicy(
        const EdacRuntimeConfig& cfg, EdacDomain domain, victorios::types::StringView programPath) noexcept
    {
        for (size_t i = 0U; i < cfg.overrideCount; ++i) {
            if (cfg.overrides[i].active && equalsCString(programPath, cfg.overrides[i].path))
                return cfg.overrides[i].policy;
        }
        const size_t idx = static_cast<size_t>(domain);
        return idx < 3U ? cfg.domains[idx] : cfg.domains[2];
    }

    /// @brief Pack active runtime flags and domain modes into one telemetry bitfield.
    /// @param cfg Active runtime configuration.
    /// @return Encoded 64-bit flags word for `EdacTelemetry::activeFlags`.
    static constexpr uint64_t encodeActiveFlags(const EdacRuntimeConfig& cfg) noexcept
    {
        uint64_t flags = static_cast<uint64_t>(cfg.bootScreen) & 0x3ULL;
        flags |= (static_cast<uint64_t>(cfg.domains[0].codec) & 0x3ULL) << 4U;
        flags |= (static_cast<uint64_t>(cfg.domains[0].enforce) & 0x3ULL) << 6U;
        flags |= (static_cast<uint64_t>(cfg.domains[1].codec) & 0x3ULL) << 8U;
        flags |= (static_cast<uint64_t>(cfg.domains[1].enforce) & 0x3ULL) << 10U;
        flags |= (static_cast<uint64_t>(cfg.domains[2].codec) & 0x3ULL) << 12U;
        flags |= (static_cast<uint64_t>(cfg.domains[2].enforce) & 0x3ULL) << 14U;
        if (cfg.scrubClflush)
            flags |= (1ULL << 16U);
        if (cfg.faultInjectSelfTest)
            flags |= (1ULL << 17U);
        return flags;
    }

private:
    /// @brief Test whether a byte represents ASCII horizontal whitespace or CR.
    /// @param ch Input byte.
    /// @return True for space, tab, or carriage return.
    static constexpr bool isSpace(uint8_t ch) noexcept
    {
        return (ch == ' ') || (ch == '\t') || (ch == '\r');
    }

    /// @brief Trim leading and trailing ASCII whitespace around `[start, end)`.
    /// @param text Configuration byte span.
    /// @param start In/out inclusive start index.
    /// @param end In/out exclusive end index.
    static constexpr void trim(victorios::types::Span<const uint8_t> text, size_t& start, size_t& end) noexcept
    {
        while ((start < end) && isSpace(text[start]))
            ++start;
        while ((end > start) && isSpace(text[end - 1U]))
            --end;
    }

    /// @brief Compare a slice against a null-terminated ASCII string literal.
    /// @param view Input string view.
    /// @param literal Null-terminated expected string.
    /// @return True when length and every character match exactly.
    static constexpr bool equalsCString(victorios::types::StringView view, const char* literal) noexcept
    {
        if (literal == nullptr)
            return false;
        size_t len = 0U;
        while (literal[len] != '\0')
            ++len;
        if (view.size() != len)
            return false;
        for (size_t i = 0U; i < len; ++i) {
            if (view[i] != literal[i])
                return false;
        }
        return true;
    }

    /// @brief Convert a byte sub-range of `text` to a `StringView`.
    /// @param text Source byte span.
    /// @param start Inclusive start index.
    /// @param end Exclusive end index.
    /// @return Slice referencing `[start, end)`.
    static constexpr victorios::types::StringView sliceView(
        victorios::types::Span<const uint8_t> text, size_t start, size_t end) noexcept
    {
        return victorios::types::StringView(
            static_cast<const char*>(static_cast<const void*>(text.data() + start)), end - start);
    }

    /// @brief Parse a bounded unsigned decimal integer strictly within `[0, maxVal]`.
    /// @param val Input decimal digits.
    /// @param maxVal Inclusive upper bound.
    /// @param outVal Output parsed integer.
    /// @return True when valid and in range.
    static constexpr bool parseUint(victorios::types::StringView val, uint32_t maxVal, uint32_t& outVal) noexcept
    {
        if (val.empty())
            return false;
        uint64_t acc = 0ULL;
        for (size_t i = 0U; i < val.size(); ++i) {
            const char ch = val[i];
            if ((ch < '0') || (ch > '9'))
                return false;
            acc = (acc * 10ULL) + static_cast<uint64_t>(ch - '0');
            if (acc > maxVal)
                return false;
        }
        outVal = static_cast<uint32_t>(acc);
        return true;
    }

    /// @brief Decode one ASCII hexadecimal digit into `0..15`.
    /// @param ch Input character.
    /// @param outNib Output nibble value.
    /// @return True when `ch` is a valid hexadecimal digit.
    static constexpr bool hexDigitValue(char ch, uint64_t& outNib) noexcept
    {
        if ((ch >= '0') && (ch <= '9')) {
            outNib = static_cast<uint64_t>(ch - '0');
            return true;
        }
        if ((ch >= 'a') && (ch <= 'f')) {
            outNib = static_cast<uint64_t>(ch - 'a') + 10ULL;
            return true;
        }
        if ((ch >= 'A') && (ch <= 'F')) {
            outNib = static_cast<uint64_t>(ch - 'A') + 10ULL;
            return true;
        }
        return false;
    }

    /// @brief Parse a `0x`-prefixed hexadecimal 64-bit address without overflow.
    /// @param val Input hex string view.
    /// @param outVal Output parsed 64-bit value.
    /// @return True when non-empty and every digit is valid hex.
    static constexpr bool parseHex64(victorios::types::StringView val, uint64_t& outVal) noexcept
    {
        if ((val.size() < 3U) || (val[0] != '0') || ((val[1] != 'x') && (val[1] != 'X')))
            return false;
        uint64_t acc = 0ULL;
        for (size_t i = 2U; i < val.size(); ++i) {
            uint64_t nib = 0ULL;
            if (!hexDigitValue(val[i], nib) || (acc > (UINT64_MAX >> 4U)))
                return false;
            acc = (acc << 4U) | nib;
        }
        outVal = acc;
        return true;
    }

    /// @brief Parse a boolean string (`true`/`false`/`1`/`0`).
    /// @param val Input string view.
    /// @param outBool Output parsed boolean.
    /// @return True when recognised.
    static constexpr bool parseBool(victorios::types::StringView val, bool& outBool) noexcept
    {
        if (equalsCString(val, "true") || equalsCString(val, "1")) {
            outBool = true;
            return true;
        }
        if (equalsCString(val, "false") || equalsCString(val, "0")) {
            outBool = false;
            return true;
        }
        return false;
    }

    /// @brief Parse a `0xSTART-0xEND` bad-frame range into `cfg`.
    /// @param val Raw range string.
    /// @param cfg Target runtime configuration.
    /// @return True when valid and room remains in `cfg.badRanges`.
    static constexpr bool parseBadRange(victorios::types::StringView val, EdacRuntimeConfig& cfg) noexcept
    {
        if (cfg.badRangeCount >= kEdacMaxBadFrameRanges)
            return false;
        size_t dash = 0U;
        while ((dash < val.size()) && (val[dash] != '-'))
            ++dash;
        if ((dash == 0U) || (dash + 1U >= val.size()))
            return false;
        uint64_t start = 0ULL;
        uint64_t end   = 0ULL;
        if (!parseHex64(victorios::types::StringView(val.data(), dash), start)
            || !parseHex64(victorios::types::StringView(val.data() + dash + 1U, val.size() - dash - 1U), end)) {
            return false;
        }
        if (start >= end)
            return false;
        cfg.badRanges[cfg.badRangeCount++] = EdacBadFrameRange { start, end };
        return true;
    }

    /// @brief Apply one `field = val` assignment to `policy` and clamp against `caps`.
    /// @param field Policy field name.
    /// @param val Assigned value string.
    /// @param policy Target policy modified in place.
    /// @param domain Owning domain for clamping.
    /// @param caps Compile-time capability ceilings.
    /// @return True when the field and value are valid.
    static constexpr bool applyPolicyField(victorios::types::StringView field, victorios::types::StringView val,
        EdacDomainPolicy& policy, EdacDomain domain, const EdacBuildCaps& caps) noexcept
    {
        if (equalsCString(field, "codec")) {
            if (!parseCodec(val, policy.codec))
                return false;
            clampPolicy(policy, domain, caps);
            return true;
        }
        if (equalsCString(field, "enforce")) {
            if (!parseEnforce(val, policy.enforce))
                return false;
            clampPolicy(policy, domain, caps);
            return true;
        }
        if (equalsCString(field, "on_ue"))
            return parseUePolicy(val, policy.onUe);
        if (equalsCString(field, "ce_threshold")) {
            if (!parseUint(val, 65535U, policy.ceThreshold))
                return false;
            clampPolicy(policy, domain, caps);
            return true;
        }
        if (equalsCString(field, "clflush"))
            return parseBool(val, policy.clflush);
        return false;
    }

    /// @brief Parse an `EdacCodec` name.
    /// @param val Input string view.
    /// @param out Output codec enumerator.
    /// @return True when recognised.
    static constexpr bool parseCodec(victorios::types::StringView val, EdacCodec& out) noexcept
    {
        if (equalsCString(val, "off")) {
            out = EdacCodec::Off;
            return true;
        }
        if (equalsCString(val, "crc32c")) {
            out = EdacCodec::Crc32c;
            return true;
        }
        if (equalsCString(val, "secded64")) {
            out = EdacCodec::SecDed64;
            return true;
        }
        if (equalsCString(val, "replica_crc")) {
            out = EdacCodec::ReplicaCrc;
            return true;
        }
        return false;
    }

    /// @brief Parse an `EdacEnforce` name.
    /// @param val Input string view.
    /// @param out Output enforcement enumerator.
    /// @return True when recognised.
    static constexpr bool parseEnforce(victorios::types::StringView val, EdacEnforce& out) noexcept
    {
        if (equalsCString(val, "scrub_ro")) {
            out = EdacEnforce::ScrubRo;
            return true;
        }
        if (equalsCString(val, "cold_seal")) {
            out = EdacEnforce::ColdSeal;
            return true;
        }
        if (equalsCString(val, "strict_trap")) {
            out = EdacEnforce::StrictTrap;
            return true;
        }
        return false;
    }

    /// @brief Parse an `EdacUePolicy` name.
    /// @param val Input string view.
    /// @param out Output uncorrectable-error policy enumerator.
    /// @return True when recognised.
    static constexpr bool parseUePolicy(victorios::types::StringView val, EdacUePolicy& out) noexcept
    {
        if (equalsCString(val, "log")) {
            out = EdacUePolicy::Log;
            return true;
        }
        if (equalsCString(val, "sigbus")) {
            out = EdacUePolicy::SigBus;
            return true;
        }
        if (equalsCString(val, "panic")) {
            out = EdacUePolicy::Panic;
            return true;
        }
        return false;
    }

    /// @brief Parse a `boot.screen` intensity value clamped to `caps`.
    /// @param val Input mode string.
    /// @param caps Compile-time capability ceilings.
    /// @param out Output boot-screen mode.
    /// @return True when recognised.
    static constexpr bool parseBootScreen(
        victorios::types::StringView val, const EdacBuildCaps& caps, EdacBootScreen& out) noexcept
    {
        if (equalsCString(val, "off")) {
            out = EdacBootScreen::Off;
            return true;
        }
        if (equalsCString(val, "quick")) {
            out = caps.allowBootScreen ? EdacBootScreen::Quick : EdacBootScreen::Off;
            return true;
        }
        if (equalsCString(val, "march_clflush")) {
            out = caps.allowBootScreen ? EdacBootScreen::MarchClflush : EdacBootScreen::Off;
            return true;
        }
        return false;
    }

    /// @brief Parse one `boot.*` key-value entry into `cfg`.
    /// @param field Key suffix after `boot.`.
    /// @param val Assigned value string.
    /// @param caps Compile-time capability ceilings.
    /// @param cfg Target runtime configuration.
    /// @return True when recognised and valid.
    static constexpr bool applyBootKey(victorios::types::StringView field, victorios::types::StringView val,
        const EdacBuildCaps& caps, EdacRuntimeConfig& cfg) noexcept
    {
        if (equalsCString(field, "screen"))
            return parseBootScreen(val, caps, cfg.bootScreen);
        if (equalsCString(field, "screen_max_frames"))
            return parseUint(val, kEdacMaxBootScreenFrames, cfg.bootScreenMaxFrames);
        if (equalsCString(field, "bad_frames"))
            return parseBadRange(val, cfg);
        if (equalsCString(field, "fault_inject")) {
            bool flag = false;
            if (!parseBool(val, flag))
                return false;
            cfg.faultInjectSelfTest = flag && caps.enableEdac && caps.allowFaultInject;
            return true;
        }
        return false;
    }

    /// @brief Find or allocate a per-program override slot matching `path`.
    /// @param path Executable path string view.
    /// @param cfg Target runtime configuration.
    /// @return Pointer to matching or new override slot, or `nullptr` when full or too long.
    static constexpr EdacProgramOverride* findOrCreateOverride(
        victorios::types::StringView path, EdacRuntimeConfig& cfg) noexcept
    {
        if (path.empty() || (path.size() >= kEdacMaxOverridePathLen))
            return nullptr;
        for (size_t i = 0U; i < cfg.overrideCount; ++i) {
            if (equalsCString(path, cfg.overrides[i].path))
                return &cfg.overrides[i];
        }
        if (cfg.overrideCount >= kEdacMaxProgramOverrides)
            return nullptr;
        EdacProgramOverride& slot = cfg.overrides[cfg.overrideCount++];
        slot.active               = true;
        for (size_t i = 0U; i < path.size(); ++i)
            slot.path[i] = path[i];
        slot.path[path.size()] = '\0';
        slot.policy            = cfg.domains[2];
        return &slot;
    }

    /// @brief Parse a single `program.<path>.<field>` assignment.
    /// @param rest Key substring following `program.`.
    /// @param val Assigned value string.
    /// @param caps Compile-time capability ceilings.
    /// @param cfg Target runtime configuration.
    /// @return True when valid.
    static constexpr bool applyProgramKey(victorios::types::StringView rest, victorios::types::StringView val,
        const EdacBuildCaps& caps, EdacRuntimeConfig& cfg) noexcept
    {
        size_t lastDot = rest.size();
        for (size_t i = 0U; i < rest.size(); ++i) {
            if (rest[i] == '.')
                lastDot = i;
        }
        if ((lastDot == 0U) || (lastDot + 1U >= rest.size()))
            return false;
        const victorios::types::StringView path(rest.data(), lastDot);
        const victorios::types::StringView field(rest.data() + lastDot + 1U, rest.size() - lastDot - 1U);
        EdacProgramOverride* slot = findOrCreateOverride(path, cfg);
        if (slot == nullptr)
            return false;
        return applyPolicyField(field, val, slot->policy, EdacDomain::Userspace, caps);
    }

    /// @brief Dispatch `kernel.*`, `servers.*`, `userspace.*`, or `program.*` policy assignments.
    /// @param key Trimmed key string.
    /// @param val Trimmed value string.
    /// @param caps Compile-time capability ceilings.
    /// @param cfg Target runtime configuration.
    /// @return True when matched and applied cleanly.
    static constexpr bool applyDomainKey(victorios::types::StringView key, victorios::types::StringView val,
        const EdacBuildCaps& caps, EdacRuntimeConfig& cfg) noexcept
    {
        if ((key.size() > 7U) && equalsCString(victorios::types::StringView(key.data(), 7U), "kernel."))
            return applyPolicyField(victorios::types::StringView(key.data() + 7U, key.size() - 7U), val, cfg.domains[0],
                EdacDomain::Kernel, caps);
        if ((key.size() > 8U) && equalsCString(victorios::types::StringView(key.data(), 8U), "servers."))
            return applyPolicyField(victorios::types::StringView(key.data() + 8U, key.size() - 8U), val, cfg.domains[1],
                EdacDomain::Servers, caps);
        if ((key.size() > 10U) && equalsCString(victorios::types::StringView(key.data(), 10U), "userspace."))
            return applyPolicyField(victorios::types::StringView(key.data() + 10U, key.size() - 10U), val,
                cfg.domains[2], EdacDomain::Userspace, caps);
        if ((key.size() > 8U) && equalsCString(victorios::types::StringView(key.data(), 8U), "program."))
            return applyProgramKey(victorios::types::StringView(key.data() + 8U, key.size() - 8U), val, caps, cfg);
        return false;
    }

    /// @brief Dispatch a validated `key = val` pair to the appropriate config section.
    /// @param key Trimmed key string.
    /// @param val Trimmed value string.
    /// @param caps Compile-time capability ceilings.
    /// @param cfg Target runtime configuration.
    /// @return True when applied cleanly.
    static constexpr bool applyKeyValue(victorios::types::StringView key, victorios::types::StringView val,
        const EdacBuildCaps& caps, EdacRuntimeConfig& cfg) noexcept
    {
        if ((key.size() > 5U) && equalsCString(victorios::types::StringView(key.data(), 5U), "boot."))
            return applyBootKey(victorios::types::StringView(key.data() + 5U, key.size() - 5U), val, caps, cfg);
        if ((key.size() > 6U) && equalsCString(victorios::types::StringView(key.data(), 6U), "scrub.")) {
            const victorios::types::StringView f(key.data() + 6U, key.size() - 6U);
            if (equalsCString(f, "pages_per_tick"))
                return parseUint(val, kEdacMaxScrubPerTick, cfg.scrubPagesPerTick);
            if (equalsCString(f, "clflush"))
                return parseBool(val, cfg.scrubClflush);
            return false;
        }
        return applyDomainKey(key, val, caps, cfg);
    }

    /// @brief Parse one configuration line skipping blank lines and `#` comments.
    /// @param text Full configuration buffer.
    /// @param start Inclusive line start index.
    /// @param end Exclusive line end index.
    /// @param caps Compile-time capability ceilings.
    /// @param cfg Target runtime configuration.
    /// @return True when empty, comment, or valid `key = value`.
    static constexpr bool parseLine(victorios::types::Span<const uint8_t> text, size_t start, size_t end,
        const EdacBuildCaps& caps, EdacRuntimeConfig& cfg) noexcept
    {
        trim(text, start, end);
        if ((start == end) || (text[start] == '#'))
            return true;
        size_t eq = start;
        while ((eq < end) && (text[eq] != '='))
            ++eq;
        if ((eq == start) || (eq + 1U >= end))
            return false;
        size_t keyStart = start;
        size_t keyEnd   = eq;
        size_t valStart = eq + 1U;
        size_t valEnd   = end;
        trim(text, keyStart, keyEnd);
        trim(text, valStart, valEnd);
        if ((keyStart == keyEnd) || (valStart == valEnd))
            return false;
        return applyKeyValue(sliceView(text, keyStart, keyEnd), sliceView(text, valStart, valEnd), caps, cfg);
    }
};

} // namespace victorios::mm
