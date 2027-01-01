#pragma once

#include "victorios/types/Freestanding.hpp"

#include <stddef.h>
#include <stdint.h>

#ifndef VICTORIOS_POSTURE_ID
#define VICTORIOS_POSTURE_ID 0
#endif
#ifndef VICTORIOS_SECURITY_PROFILE_ID
#define VICTORIOS_SECURITY_PROFILE_ID 0
#endif

/// @brief Unified deployment posture policy resolution and parsing.
namespace victorios::sys {

/// @brief Named deployment posture presets mapping intent to reliability and security controls.
/// @satisfies VICTORIOS-POSTURE-001-02
enum class PostureId : uint8_t {
    /// @brief Manual custom mode preserving legacy reliability flags and baseline security defaults.
    Custom = 0U,
    /// @brief Desktop workstation preset targeting `>= 512 MB` OS `RAM` and outbound stateful filtering.
    Workstation = 1U,
    /// @brief Aging homelab preset enabling software `EDAC` and standby redundancy at `>= 1536 MB` `RAM`.
    AgingHomelab = 2U,
    /// @brief Internet service preset enforcing signed execution and manifest default-deny firewall at `>= 2048 MB`
    /// `RAM`.
    InternetService = 3U,
    /// @brief Critical infrastructure preset enforcing `TMR`, `EDAC`, signed execution, and `TPM 2.0` at `>= 4096 MB`
    /// `RAM`.
    CriticalInfrastructure = 4U
};

/// @brief Security hardening profile tier orthogonal to software reliability presets.
/// @satisfies VICTORIOS-POSTURE-001-02
enum class SecurityProfileId : uint8_t {
    /// @brief Baseline backwards-compatible profile preserving existing test behaviour.
    Baseline = 0U,
    /// @brief Hardened profile enabling outbound stateful filtering and memory protections.
    Hardened = 1U,
    /// @brief Internet profile enabling mandatory code signing and manifest default-deny firewall.
    Internet = 2U,
    /// @brief High-assurance profile adding mandatory `TPM 2.0` sealing and strict trap enforcement.
    HighAssurance = 3U
};

/// @brief Default packet-filter operating mode derived from posture or configuration.
/// @satisfies VICTORIOS-POSTURE-001-02
enum class FirewallDefaultMode : uint8_t {
    /// @brief Permissive custom mode preserving existing conformance traffic.
    Permissive = 0U,
    /// @brief Loopback plus outbound stateful allow with inbound `WAN` default-deny.
    OutboundStateful = 1U,
    /// @brief Strict inbound and outbound manifest-only default-deny filtering.
    ManifestDefaultDeny = 2U
};

/// @brief Resolved posture floors, `SI` memory budgets, and runtime enforcement flags.
/// @satisfies VICTORIOS-POSTURE-001-02
struct PosturePolicy {
    /// @brief Active unified posture identifier.
    PostureId posture { PostureId::Custom };
    /// @brief Active security profile tier.
    SecurityProfileId securityProfile { SecurityProfileId::Baseline };
    /// @brief Default packet-filter mode.
    FirewallDefaultMode firewallMode { FirewallDefaultMode::Permissive };
    /// @brief Minimum host `RAM` floor in `MB` required for OS boot.
    uint32_t minRamMb { 512U };
    /// @brief Minimum host `RAM` floor in `MB` required for `Qwen3.5-2B` local advisor.
    uint32_t advisor2bRamMb { 3072U };
    /// @brief Minimum host `RAM` floor in `MB` required for `Qwen3.5-4B` local advisor.
    uint32_t advisor4bRamMb { 4096U };
    /// @brief Maximum permitted `IPC` latency overhead percentage (`0..100`).
    uint8_t maxIpcOverheadPct { 0U };
    /// @brief True when mandatory dual-signature and Merkle execution checks apply.
    bool requireSignedExec { false };
    /// @brief True when missing `TPM 2.0` sealing hardware must fail closed.
    bool requireTpm2 { false };
    /// @brief True when software `RAM` `EDAC` protection defaults to enabled.
    bool enableEdac { false };
    /// @brief True when `(V, K, S)` redundancy groups default to enabled.
    bool enableRedundancy { false };
    /// @brief True when `TMR` majority-voting groups are permitted.
    bool allowTmr { false };
    /// @brief True when strict-trap `EDAC` stepping is permitted.
    bool allowStrictTrap { false };
};

/// @brief Pure freestanding resolver and line parser for `/etc/security_posture.conf`.
/// @satisfies VICTORIOS-POSTURE-001-02
class SecurityPostureParser {
public:
    /// @brief Resolve default policy values for a posture preset and custom security profile.
    /// @param posture Target posture identifier.
    /// @param customSecurity Security profile applied when `posture == PostureId::Custom`.
    /// @return Resolved `PosturePolicy` carrying metric `SI` budgets and flags.
    static constexpr PosturePolicy resolvePolicy(
        PostureId posture, SecurityProfileId customSecurity = SecurityProfileId::Baseline) noexcept
    {
        switch (posture) {
        case PostureId::Workstation:
            return makePresetPolicy(
                PostureId::Workstation, SecurityProfileId::Baseline, FirewallDefaultMode::OutboundStateful, 512U, 0U);
        case PostureId::AgingHomelab:
            return makePresetPolicy(
                PostureId::AgingHomelab, SecurityProfileId::Hardened, FirewallDefaultMode::OutboundStateful, 1536U, 5U);
        case PostureId::InternetService:
            return makePresetPolicy(PostureId::InternetService, SecurityProfileId::Internet,
                FirewallDefaultMode::ManifestDefaultDeny, 2048U, 8U);
        case PostureId::CriticalInfrastructure:
            return makePresetPolicy(PostureId::CriticalInfrastructure, SecurityProfileId::HighAssurance,
                FirewallDefaultMode::ManifestDefaultDeny, 4096U, 20U);
        case PostureId::Custom:
            return applyCustomSecurity(customSecurity);
        default:
            return applyCustomSecurity(customSecurity);
        }
    }

    /// @brief Return the compile-time posture policy selected by CMake build macros.
    /// @return Policy corresponding to `VICTORIOS_POSTURE_ID` and `VICTORIOS_SECURITY_PROFILE_ID`.
    static constexpr PosturePolicy compileTimePolicy() noexcept
    {
        const PostureId posture = static_cast<PostureId>(
            ((VICTORIOS_POSTURE_ID >= 0) && (VICTORIOS_POSTURE_ID <= 4)) ? VICTORIOS_POSTURE_ID : 0);
        const SecurityProfileId sec = static_cast<SecurityProfileId>(
            ((VICTORIOS_SECURITY_PROFILE_ID >= 0) && (VICTORIOS_SECURITY_PROFILE_ID <= 3))
                ? VICTORIOS_SECURITY_PROFILE_ID
                : 0);
        return resolvePolicy(posture, sec);
    }

    /// @brief Check whether available host `RAM` in `MB` satisfies the active policy floor.
    /// @param policy Resolved posture policy.
    /// @param hostRamMb Detected host `RAM` in `MB`.
    /// @return True when `hostRamMb >= policy.minRamMb`.
    static constexpr bool checkHostRamFloor(const PosturePolicy& policy, uint32_t hostRamMb) noexcept
    {
        return hostRamMb >= policy.minRamMb;
    }

    /// @brief Parse `/etc/security_posture.conf` key-value lines with fail-closed validation.
    /// @param text Raw configuration byte span.
    /// @param out Destination posture policy overwritten on success.
    /// @return True when every non-comment line is valid and `host_ram_mb` meets the resolved floor.
    static constexpr bool parse(victorios::types::Span<const uint8_t> text, PosturePolicy& out) noexcept
    {
        PosturePolicy candidate = resolvePolicy(PostureId::Custom, SecurityProfileId::Baseline);
        uint32_t hostRamMb      = candidate.minRamMb;
        bool hasHostRam         = false;
        size_t pos              = 0U;
        while (pos < text.size()) {
            size_t end = pos;
            while ((end < text.size()) && (text[end] != static_cast<uint8_t>('\n'))) {
                ++end;
            }
            const victorios::types::StringView line = trim(victorios::types::StringView(
                static_cast<const char*>(static_cast<const void*>(text.data() + pos)), end - pos));
            pos                                     = (end < text.size()) ? (end + 1U) : end;
            if (line.empty() || (line[0] == '#')) {
                continue;
            }
            if (!parseLine(line, candidate, hostRamMb, hasHostRam)) {
                return false;
            }
        }
        if (hasHostRam && !checkHostRamFloor(candidate, hostRamMb)) {
            return false;
        }
        out = candidate;
        return true;
    }

private:
    /// @brief Construct a named preset policy from its core metric `SI` budgets.
    /// @param posture Preset identifier.
    /// @param sec Security profile tier.
    /// @param fw Default packet-filter mode.
    /// @param minRamMb Minimum host `RAM` floor in `MB`.
    /// @param maxIpcPct Maximum `IPC` overhead percentage.
    /// @return Initialised `PosturePolicy`.
    static constexpr PosturePolicy makePresetPolicy(
        PostureId posture, SecurityProfileId sec, FirewallDefaultMode fw, uint32_t minRamMb, uint8_t maxIpcPct) noexcept
    {
        const bool reliable = (posture != PostureId::Workstation);
        const bool critical = (posture == PostureId::CriticalInfrastructure);
        return PosturePolicy {
            .posture           = posture,
            .securityProfile   = sec,
            .firewallMode      = fw,
            .minRamMb          = minRamMb,
            .advisor2bRamMb    = 3072U,
            .advisor4bRamMb    = 4096U,
            .maxIpcOverheadPct = maxIpcPct,
            .requireSignedExec = (posture == PostureId::InternetService) || critical,
            .requireTpm2       = critical,
            .enableEdac        = reliable,
            .enableRedundancy  = reliable,
            .allowTmr          = critical,
            .allowStrictTrap   = critical,
        };
    }

    /// @brief Derive custom posture defaults from an explicit security profile tier.
    /// @param sec Selected security profile identifier.
    /// @return Custom `PosturePolicy` carrying profile-appropriate flags.
    static constexpr PosturePolicy applyCustomSecurity(SecurityProfileId sec) noexcept
    {
        PosturePolicy policy {};
        policy.posture         = PostureId::Custom;
        policy.securityProfile = sec;
        policy.minRamMb        = 512U;
        policy.advisor2bRamMb  = 3072U;
        policy.advisor4bRamMb  = 4096U;
        if (sec == SecurityProfileId::Hardened) {
            policy.firewallMode = FirewallDefaultMode::OutboundStateful;
        } else if (sec == SecurityProfileId::Internet) {
            policy.firewallMode      = FirewallDefaultMode::ManifestDefaultDeny;
            policy.requireSignedExec = true;
        } else if (sec == SecurityProfileId::HighAssurance) {
            policy.firewallMode      = FirewallDefaultMode::ManifestDefaultDeny;
            policy.requireSignedExec = true;
            policy.requireTpm2       = true;
        } else {
            policy.firewallMode = FirewallDefaultMode::Permissive;
        }
        return policy;
    }

    /// @brief Trim leading and trailing ASCII whitespace from a string view.
    /// @param view Input slice.
    /// @return Trimmed view.
    static constexpr victorios::types::StringView trim(victorios::types::StringView view) noexcept
    {
        size_t start = 0U;
        size_t stop  = view.size();
        while ((start < stop) && isSpace(view[start])) {
            ++start;
        }
        while ((stop > start) && isSpace(view[stop - 1U])) {
            --stop;
        }
        return victorios::types::StringView(view.data() + start, stop - start);
    }

    /// @brief Return true for ASCII space, tab, or carriage return.
    /// @param ch Input character.
    /// @return True when `ch` is whitespace.
    static constexpr bool isSpace(char ch) noexcept
    {
        return (ch == ' ') || (ch == '\t') || (ch == '\r');
    }

    /// @brief Compare two string views for exact byte equality.
    /// @param lhs First string view.
    /// @param rhs Second string view.
    /// @return True when lengths and contents match.
    static constexpr bool equals(victorios::types::StringView lhs, victorios::types::StringView rhs) noexcept
    {
        if (lhs.size() != rhs.size()) {
            return false;
        }
        for (size_t i = 0U; i < lhs.size(); ++i) {
            if (lhs[i] != rhs[i]) {
                return false;
            }
        }
        return true;
    }

    /// @brief Parse one `key = value` line and update candidate state.
    /// @param line Trimmed non-comment line.
    /// @param cfg Candidate policy mutated on match.
    /// @param hostRamMb Optional detected host `RAM` value in `MB`.
    /// @param hasHostRam True once `host_ram_mb` is parsed.
    /// @return True when the line is valid.
    static constexpr bool parseLine(
        victorios::types::StringView line, PosturePolicy& cfg, uint32_t& hostRamMb, bool& hasHostRam) noexcept
    {
        size_t eq = line.size();
        for (size_t i = 0U; i < line.size(); ++i) {
            if (line[i] == '=') {
                eq = i;
                break;
            }
        }
        if ((eq == 0U) || ((eq + 1U) >= line.size())) {
            return false;
        }
        const victorios::types::StringView key = trim(victorios::types::StringView(line.data(), eq));
        const victorios::types::StringView val
            = trim(victorios::types::StringView(line.data() + eq + 1U, line.size() - eq - 1U));
        return applyKeyValue(key, val, cfg, hostRamMb, hasHostRam);
    }

    /// @brief Parse and enforce monotonic floor on `security_profile`.
    /// @param val Profile name slice.
    /// @param cfg Candidate policy mutated on success.
    /// @return True when valid and not below active preset floor.
    static constexpr bool applySecurityProfile(victorios::types::StringView val, PosturePolicy& cfg) noexcept
    {
        SecurityProfileId parsedSec = cfg.securityProfile;
        if (!parseSecurityName(val, parsedSec)) {
            return false;
        }
        if ((cfg.posture != PostureId::Custom)
            && (static_cast<uint8_t>(parsedSec) < static_cast<uint8_t>(resolvePolicy(cfg.posture).securityProfile))) {
            return false;
        }
        cfg.securityProfile = parsedSec;
        return true;
    }

    /// @brief Parse and enforce monotonic floor on `firewall_mode`.
    /// @param val Mode name slice.
    /// @param cfg Candidate policy mutated on success.
    /// @return True when valid and not below active preset floor.
    static constexpr bool applyFirewallMode(victorios::types::StringView val, PosturePolicy& cfg) noexcept
    {
        FirewallDefaultMode parsedFw = cfg.firewallMode;
        if (!parseFirewallName(val, parsedFw)) {
            return false;
        }
        if ((cfg.posture != PostureId::Custom)
            && (static_cast<uint8_t>(parsedFw) < static_cast<uint8_t>(resolvePolicy(cfg.posture).firewallMode))) {
            return false;
        }
        cfg.firewallMode = parsedFw;
        return true;
    }

    /// @brief Parse and enforce monotonic floor on a boolean preset requirement.
    /// @param val Token slice (`"true"` or `"false"`).
    /// @param floorRequired True when active preset requires the control enabled.
    /// @param out Target boolean field updated on success.
    /// @return True when valid and not downgraded below `floorRequired`.
    static constexpr bool applyBoolFloor(victorios::types::StringView val, bool floorRequired, bool& out) noexcept
    {
        bool parsed = out;
        if (!parseBool(val, parsed)) {
            return false;
        }
        if (floorRequired && !parsed) {
            return false;
        }
        out = parsed;
        return true;
    }

    /// @brief Apply one validated key-value assignment to the candidate policy.
    /// @param key Configuration key token.
    /// @param val Configuration value token.
    /// @param cfg Candidate policy mutated on success.
    /// @param hostRamMb Host `RAM` value updated when `key == "host_ram_mb"`.
    /// @param hasHostRam Presence flag updated when `key == "host_ram_mb"`.
    /// @return True when the key and value are recognised and in bounds.
    static constexpr bool applyKeyValue(victorios::types::StringView key, victorios::types::StringView val,
        PosturePolicy& cfg, uint32_t& hostRamMb, bool& hasHostRam) noexcept
    {
        if (equals(key, victorios::types::StringView("posture", 7U))) {
            return parsePostureName(val, cfg);
        }
        if (equals(key, victorios::types::StringView("security_profile", 16U))) {
            return applySecurityProfile(val, cfg);
        }
        if (equals(key, victorios::types::StringView("firewall_mode", 13U))) {
            return applyFirewallMode(val, cfg);
        }
        const bool hasPreset      = cfg.posture != PostureId::Custom;
        const PosturePolicy floor = hasPreset ? resolvePolicy(cfg.posture) : cfg;
        if (equals(key, victorios::types::StringView("require_signed_exec", 19U))) {
            return applyBoolFloor(val, hasPreset && floor.requireSignedExec, cfg.requireSignedExec);
        }
        if (equals(key, victorios::types::StringView("require_tpm2", 12U))) {
            return applyBoolFloor(val, hasPreset && floor.requireTpm2, cfg.requireTpm2);
        }
        if (equals(key, victorios::types::StringView("host_ram_mb", 11U))) {
            hasHostRam = true;
            return parseU32(val, 512U, 1048576U, hostRamMb);
        }
        return false;
    }

    /// @brief Parse a posture preset name and apply its baseline defaults.
    /// @param val Preset name slice.
    /// @param cfg Candidate policy overwritten with preset defaults.
    /// @return True for a recognised preset name.
    static constexpr bool parsePostureName(victorios::types::StringView val, PosturePolicy& cfg) noexcept
    {
        if (equals(val, victorios::types::StringView("custom", 6U))) {
            cfg = resolvePolicy(PostureId::Custom, cfg.securityProfile);
            return true;
        }
        if (equals(val, victorios::types::StringView("workstation", 11U))) {
            cfg = resolvePolicy(PostureId::Workstation);
            return true;
        }
        if (equals(val, victorios::types::StringView("aging_homelab", 13U))) {
            cfg = resolvePolicy(PostureId::AgingHomelab);
            return true;
        }
        if (equals(val, victorios::types::StringView("internet_service", 16U))) {
            cfg = resolvePolicy(PostureId::InternetService);
            return true;
        }
        if (equals(val, victorios::types::StringView("critical_infrastructure", 23U))) {
            cfg = resolvePolicy(PostureId::CriticalInfrastructure);
            return true;
        }
        return false;
    }

    /// @brief Parse a security profile tier name.
    /// @param val Profile name slice.
    /// @param out Destination security profile enum.
    /// @return True for a recognised security profile name.
    static constexpr bool parseSecurityName(victorios::types::StringView val, SecurityProfileId& out) noexcept
    {
        if (equals(val, victorios::types::StringView("baseline", 8U))) {
            out = SecurityProfileId::Baseline;
            return true;
        }
        if (equals(val, victorios::types::StringView("hardened", 8U))) {
            out = SecurityProfileId::Hardened;
            return true;
        }
        if (equals(val, victorios::types::StringView("internet", 8U))) {
            out = SecurityProfileId::Internet;
            return true;
        }
        if (equals(val, victorios::types::StringView("high_assurance", 14U))) {
            out = SecurityProfileId::HighAssurance;
            return true;
        }
        return false;
    }

    /// @brief Parse a firewall default mode name.
    /// @param val Mode name slice.
    /// @param out Destination firewall mode enum.
    /// @return True for a recognised firewall mode name.
    static constexpr bool parseFirewallName(victorios::types::StringView val, FirewallDefaultMode& out) noexcept
    {
        if (equals(val, victorios::types::StringView("permissive", 10U))) {
            out = FirewallDefaultMode::Permissive;
            return true;
        }
        if (equals(val, victorios::types::StringView("outbound_stateful", 17U))) {
            out = FirewallDefaultMode::OutboundStateful;
            return true;
        }
        if (equals(val, victorios::types::StringView("manifest_default_deny", 21U))) {
            out = FirewallDefaultMode::ManifestDefaultDeny;
            return true;
        }
        return false;
    }

    /// @brief Parse a strict boolean token (`"true"` or `"false"`).
    /// @param val Token slice.
    /// @param out Destination boolean.
    /// @return True when token equals `"true"` or `"false"`.
    static constexpr bool parseBool(victorios::types::StringView val, bool& out) noexcept
    {
        if (equals(val, victorios::types::StringView("true", 4U))) {
            out = true;
            return true;
        }
        if (equals(val, victorios::types::StringView("false", 5U))) {
            out = false;
            return true;
        }
        return false;
    }

    /// @brief Parse a bounded unsigned 32-bit decimal integer without overflow.
    /// @param val Digit slice.
    /// @param minVal Inclusive minimum bound.
    /// @param maxVal Inclusive maximum bound.
    /// @param out Destination integer written on success.
    /// @return True when `val` contains digits within `[minVal, maxVal]`.
    static constexpr bool parseU32(
        victorios::types::StringView val, uint32_t minVal, uint32_t maxVal, uint32_t& out) noexcept
    {
        if (val.empty()) {
            return false;
        }
        uint64_t acc = 0ULL;
        for (size_t i = 0U; i < val.size(); ++i) {
            const char ch = val[i];
            if ((ch < '0') || (ch > '9')) {
                return false;
            }
            const uint64_t digit = static_cast<uint64_t>(ch - '0');
            if (acc > ((static_cast<uint64_t>(maxVal) - digit) / 10ULL)) {
                return false;
            }
            acc = (acc * 10ULL) + digit;
        }
        if (acc < static_cast<uint64_t>(minVal)) {
            return false;
        }
        out = static_cast<uint32_t>(acc);
        return true;
    }
};

} // namespace victorios::sys
