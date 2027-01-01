#pragma once

#include "victorios/sys/SecurityPosture.hpp"
#include "victorios/types/Freestanding.hpp"

#include <stddef.h>
#include <stdint.h>

#ifndef VICTORIOS_REDUNDANCY_ENABLE
#define VICTORIOS_REDUNDANCY_ENABLE 1
#endif
#ifndef VICTORIOS_REDUNDANCY_ALLOW_LOCKSTEP
#define VICTORIOS_REDUNDANCY_ALLOW_LOCKSTEP 1
#endif
#ifndef VICTORIOS_REDUNDANCY_ALLOW_TMR
#define VICTORIOS_REDUNDANCY_ALLOW_TMR 1
#endif
#ifndef VICTORIOS_REDUNDANCY_ALLOW_SIMPLEX
#define VICTORIOS_REDUNDANCY_ALLOW_SIMPLEX 1
#endif

/// @brief Configurable `(V, K, S)` redundancy policies, voting, and failover supervision.
namespace victorios::sys {

/// @brief Maximum concurrently configured redundancy groups.
inline constexpr size_t kMaxRedundancyGroups = 8U;

/// @brief Maximum total replicas (`V + S`) allowed inside one redundancy group.
inline constexpr size_t kMaxRedundancyReplicas = 4U;

/// @brief Maximum null-terminated byte length of a redundancy group name.
inline constexpr size_t kMaxGroupNameLen = 32U;

/// @brief Default slow idle heartbeat timeout interval in scheduler ticks (`100 Hz` -> `5.0 s`).
inline constexpr uint64_t kDefaultHeartbeatTicks = 500ULL;

/// @brief Default tight in-flight IPC handler deadline in scheduler ticks (`100 Hz` -> `0.5 s`).
inline constexpr uint64_t kDefaultInflightTicks = 50ULL;

/// @brief Operating mode derived from a validated `(V, K, S)` tuple.
/// @satisfies VICTORIOS-REDUND-001-01
enum class RedundancyMode : uint8_t {
    /// @brief Redundancy disabled for this group.
    Off = 0U,
    /// @brief Single active primary with zero or more gated hot-standby shadows.
    ActiveStandby = 1U,
    /// @brief Two active voters requiring unanimous agreement (`V == 2, K == 2`).
    Lockstep = 2U,
    /// @brief Three or more active voters using majority quorum (`V >= 3`).
    Tmr = 3U
};

/// @brief Compile-time capability ceilings enforced by CMake build options.
/// @satisfies VICTORIOS-REDUND-001-01
struct RedundancyBuildCaps {
    /// @brief True when redundancy support is compiled in.
    bool enabled { false };
    /// @brief True when dual-core lockstep (`V == 2`) is permitted.
    bool allowLockstep { false };
    /// @brief True when `TMR` voting (`V >= 3`) is permitted.
    bool allowTmr { false };
    /// @brief True when Simplex safe fallback is permitted.
    bool allowSimplex { false };
};

/// @brief Return compile-time redundancy capability ceilings from active build macros.
/// @return Capability descriptor matching the current build configuration.
/// @satisfies VICTORIOS-REDUND-001-01
constexpr RedundancyBuildCaps defaultRedundancyBuildCaps() noexcept
{
    return RedundancyBuildCaps {
        .enabled       = (VICTORIOS_REDUNDANCY_ENABLE != 0),
        .allowLockstep = (VICTORIOS_REDUNDANCY_ALLOW_LOCKSTEP != 0),
        .allowTmr      = (VICTORIOS_REDUNDANCY_ALLOW_TMR != 0),
        .allowSimplex  = (VICTORIOS_REDUNDANCY_ALLOW_SIMPLEX != 0),
    };
}

/// @brief Configuration descriptor defining one `(V, K, S)` redundancy group.
/// @satisfies VICTORIOS-REDUND-001-01
struct RedundancyGroupSpec {
    /// @brief Short logical group name (for example `"drv"`, `"net"`, `"vfs"`).
    char name[kMaxGroupNameLen] {};
    /// @brief Logical service identifier mapped to the supervised server.
    uint32_t serviceId { 0U };
    /// @brief Active voter count `V` (`1..4`).
    uint8_t voters { 0U };
    /// @brief Quorum threshold `K` (`1 <= K <= V`, `2 * K > V`).
    uint8_t quorum { 0U };
    /// @brief Hot-standby shadow count `S` (`V + S <= 4`).
    uint8_t standbys { 0U };
    /// @brief Heartbeat expiry threshold in scheduler ticks.
    uint64_t heartbeatTimeoutTicks { 0ULL };
    /// @brief In-flight IPC handler expiry threshold in scheduler ticks (`0` disables in-flight checks).
    uint64_t inflightTimeoutTicks { 0ULL };
    /// @brief True when `inflight_ticks` was explicitly specified in config.
    bool inflightTimeoutConfigured { false };
    /// @brief Bitmask of allowed logical `CPU` indices (`0` allows all CPUs).
    uint32_t cpuMask { 0U };
    /// @brief True when quorum loss degrades safely to Simplex operation.
    bool simplexFallback { false };
    /// @brief True when uncorrectable `EDAC` faults trigger immediate replica cutover.
    bool autoCutoverOnEdacUe { false };
    /// @brief True when replicas receive disjoint `SMP` core affinities.
    bool distinctCpuAffinity { false };
    /// @brief True when this group slot is active and enforced.
    bool enabled { false };

    /// @brief Reset every configuration field explicitly without synthesised assignment.
    constexpr void clear() noexcept
    {
        for (size_t i = 0U; i < kMaxGroupNameLen; ++i)
            name[i] = '\0';
        serviceId                 = 0U;
        voters                    = 0U;
        quorum                    = 0U;
        standbys                  = 0U;
        heartbeatTimeoutTicks     = 0ULL;
        inflightTimeoutTicks      = 0ULL;
        inflightTimeoutConfigured = false;
        cpuMask                   = 0U;
        simplexFallback           = false;
        autoCutoverOnEdacUe       = false;
        distinctCpuAffinity       = false;
        enabled                   = false;
    }
};

/// @brief Complete parsed `/etc/redundancy.conf` runtime configuration table.
/// @satisfies VICTORIOS-REDUND-001-01
struct RedundancyRuntimeConfig {
    /// @brief Fixed array of configured redundancy group descriptors.
    RedundancyGroupSpec groups[kMaxRedundancyGroups] {};
    /// @brief Number of populated entries in `groups`.
    size_t groupCount { 0U };
    /// @brief Default heartbeat timeout applied when a group omits `heartbeat_ticks`.
    uint64_t defaultHeartbeatTicks { 0ULL };
    /// @brief Default in-flight IPC timeout applied when a group omits `inflight_ticks`.
    uint64_t defaultInflightTicks { 0ULL };
    /// @brief Master runtime enable flag clamped by build capabilities.
    bool enabled { false };
};

/// @brief Pure parser, validator, and build-cap clamper for `/etc/redundancy.conf`.
/// @satisfies VICTORIOS-REDUND-001-01
class RedundancyConfigParser {
public:
    /// @brief Verify whether `(voters, quorum, standbys)` satisfies strict-quorum and capacity bounds.
    /// @param voters Active voter count `V`.
    /// @param quorum Quorum threshold `K`.
    /// @param standbys Hot-standby shadow count `S`.
    /// @return True when `1 <= V <= 4`, `1 <= K <= V`, `2 * K > V`, and `V + S <= 4`.
    static constexpr bool isValidTuple(uint8_t voters, uint8_t quorum, uint8_t standbys) noexcept
    {
        if ((voters < 1U) || (voters > kMaxRedundancyReplicas))
            return false;
        if ((quorum < 1U) || (quorum > voters))
            return false;
        if ((static_cast<uint32_t>(quorum) * 2U) <= static_cast<uint32_t>(voters))
            return false;
        return (static_cast<uint32_t>(voters) + static_cast<uint32_t>(standbys)) <= kMaxRedundancyReplicas;
    }

    /// @brief Classify a validated `(voters, standbys)` pair into its operating mode.
    /// @param voters Active voter count `V`.
    /// @param standbys Hot-standby shadow count `S`.
    /// @return Matching `RedundancyMode`, or `RedundancyMode::Off` when `voters == 0`.
    static constexpr RedundancyMode modeForTuple(uint8_t voters, uint8_t standbys) noexcept
    {
        (void)standbys;
        if (voters == 0U)
            return RedundancyMode::Off;
        if (voters == 1U)
            return RedundancyMode::ActiveStandby;
        if (voters == 2U)
            return RedundancyMode::Lockstep;
        return RedundancyMode::Tmr;
    }

    /// @brief Clamp one group specification to fit within compile-time build capabilities.
    /// @param spec Candidate group descriptor.
    /// @param caps Active build capability ceilings.
    /// @return Clamped group descriptor preserving `isValidTuple` whenever enabled.
    static constexpr RedundancyGroupSpec clampSpec(RedundancyGroupSpec spec, RedundancyBuildCaps caps) noexcept
    {
        if (!caps.enabled) {
            spec.enabled         = false;
            spec.voters          = 0U;
            spec.quorum          = 0U;
            spec.standbys        = 0U;
            spec.simplexFallback = false;
            return spec;
        }
        if ((spec.voters >= 3U) && !caps.allowTmr)
            clampTmrDown(spec, caps);
        if ((spec.voters == 2U) && !caps.allowLockstep)
            clampLockstepDown(spec);
        if (!caps.allowSimplex)
            spec.simplexFallback = false;
        if (spec.enabled && !isValidTuple(spec.voters, spec.quorum, spec.standbys)) {
            spec.voters   = 1U;
            spec.quorum   = 1U;
            spec.standbys = 0U;
        }
        return spec;
    }

    /// @brief Return default core server redundancy groups clamped to `caps`.
    /// @param caps Active build capability ceilings.
    /// @return Default configuration containing `drv`, `net`, and `vfs` groups.
    static constexpr RedundancyRuntimeConfig defaultConfig(RedundancyBuildCaps caps) noexcept
    {
        RedundancyRuntimeConfig cfg {};
        cfg.defaultHeartbeatTicks = kDefaultHeartbeatTicks;
        cfg.defaultInflightTicks  = kDefaultInflightTicks;
        cfg.enabled               = caps.enabled;
        if (!caps.enabled)
            return cfg;

        cfg.groups[0]  = clampSpec(makeDefaultSpec("drv", 1U, 1U, 1U, 1U), caps);
        cfg.groups[1]  = clampSpec(makeDefaultSpec("net", 4U, 2U, 2U, 1U), caps);
        cfg.groups[2]  = clampSpec(makeDefaultSpec("vfs", 3U, 3U, 2U, 1U), caps);
        cfg.groupCount = 3U;
        return cfg;
    }

    /// @brief Parse `/etc/redundancy.conf` text into `outCfg`, failing closed to defaults on errors.
    /// @param text Raw configuration file bytes.
    /// @param caps Active build capability ceilings.
    /// @param outCfg Destination runtime configuration object.
    /// @return True when every line parsed cleanly and every group tuple stayed valid.
    static constexpr bool parse(
        victorios::types::Span<const uint8_t> text, RedundancyBuildCaps caps, RedundancyRuntimeConfig& outCfg) noexcept
    {
        outCfg = defaultConfig(caps);
        if (text.empty())
            return true;

        RedundancyRuntimeConfig candidate {};
        candidate.defaultHeartbeatTicks = kDefaultHeartbeatTicks;
        candidate.defaultInflightTicks  = kDefaultInflightTicks;
        candidate.enabled               = caps.enabled;
        if (!parseLines(text, candidate))
            return false;

        if (!finalizeGroups(candidate, caps))
            return false;
        outCfg = candidate;
        return true;
    }

    /// @brief Return recommended idle receive timeout (`heartbeatTimeoutTicks / 2`) for periodic heartbeats.
    /// @param heartbeatTimeoutTicks Configured idle heartbeat timeout in scheduler ticks.
    /// @return Recommended timed-receive interval in ticks, or `0` when disabled.
    static constexpr uint64_t recommendedIdleWakeTicks(uint64_t heartbeatTimeoutTicks) noexcept
    {
        if (heartbeatTimeoutTicks == 0ULL)
            return 0ULL;
        return heartbeatTimeoutTicks >= 2ULL ? (heartbeatTimeoutTicks / 2ULL) : 1ULL;
    }

    /// @brief Pack runtime enable state and per-group modes into a 64-bit telemetry bitfield.
    /// @param cfg Active redundancy runtime configuration.
    /// @return Encoded bitfield (`bit 0`: enabled, bits `4 + 4*i`: mode + count).
    static constexpr uint64_t encodeActiveFlags(const RedundancyRuntimeConfig& cfg) noexcept
    {
        uint64_t flags = cfg.enabled ? 1ULL : 0ULL;
        for (size_t i = 0U; (i < cfg.groupCount) && (i < kMaxRedundancyGroups); ++i) {
            if (!cfg.groups[i].enabled)
                continue;
            const uint64_t mode = static_cast<uint64_t>(modeForTuple(cfg.groups[i].voters, cfg.groups[i].standbys));
            const uint64_t v
                = static_cast<uint64_t>(cfg.groups[i].voters > 0U ? (cfg.groups[i].voters - 1U) : 0U) & 0x3ULL;
            flags |= ((mode & 0x3ULL) | (v << 2U)) << (4U + (i * 4U));
        }
        return flags;
    }

private:
    /// @brief Build one default group specification without whole-struct runtime helpers.
    /// @param name Short group identifier string.
    /// @param serviceId Supervised logical service identifier.
    /// @param voters Active voter count `V`.
    /// @param quorum Quorum threshold `K`.
    /// @param standbys Hot-standby shadow count `S`.
    /// @return Populated `RedundancyGroupSpec`.
    static constexpr RedundancyGroupSpec makeDefaultSpec(
        const char* name, uint32_t serviceId, uint8_t voters, uint8_t quorum, uint8_t standbys) noexcept
    {
        RedundancyGroupSpec spec {};
        copyName(spec.name, victorios::types::StringView(name, viewLen(name)));
        spec.serviceId                 = serviceId;
        spec.voters                    = voters;
        spec.quorum                    = quorum;
        spec.standbys                  = standbys;
        spec.heartbeatTimeoutTicks     = kDefaultHeartbeatTicks;
        spec.inflightTimeoutTicks      = kDefaultInflightTicks;
        spec.inflightTimeoutConfigured = true;
        spec.cpuMask                   = 0U;
        spec.simplexFallback           = (voters >= 2U);
        spec.autoCutoverOnEdacUe       = true;
        spec.distinctCpuAffinity       = true;
        spec.enabled                   = true;
        return spec;
    }

    /// @brief Downgrade a `TMR` group when `allowTmr` is disabled.
    /// @param spec Group descriptor to clamp in place.
    /// @param caps Active build capability ceilings.
    static constexpr void clampTmrDown(RedundancyGroupSpec& spec, RedundancyBuildCaps caps) noexcept
    {
        if (caps.allowLockstep) {
            spec.voters = 2U;
            spec.quorum = 2U;
        } else {
            spec.voters = 1U;
            spec.quorum = 1U;
        }
        if ((static_cast<uint32_t>(spec.voters) + static_cast<uint32_t>(spec.standbys)) > kMaxRedundancyReplicas)
            spec.standbys = static_cast<uint8_t>(kMaxRedundancyReplicas - static_cast<size_t>(spec.voters));
    }

    /// @brief Downgrade a Lockstep group to Active-Standby when `allowLockstep` is disabled.
    /// @param spec Group descriptor to clamp in place.
    static constexpr void clampLockstepDown(RedundancyGroupSpec& spec) noexcept
    {
        spec.voters = 1U;
        spec.quorum = 1U;
        if (spec.standbys >= kMaxRedundancyReplicas)
            spec.standbys = static_cast<uint8_t>(kMaxRedundancyReplicas - 1U);
    }

    /// @brief Compute bounded length of a literal C string.
    /// @param s Null-terminated literal string.
    /// @return Length capped at `kMaxGroupNameLen - 1`.
    static constexpr size_t viewLen(const char* s) noexcept
    {
        size_t len = 0U;
        while ((s != nullptr) && (s[len] != '\0') && ((len + 1U) < kMaxGroupNameLen))
            ++len;
        return len;
    }

    /// @brief Copy a `StringView` into a fixed null-terminated group name buffer.
    /// @param dst Output buffer of size `kMaxGroupNameLen`.
    /// @param src Source name slice.
    static constexpr void copyName(char (&dst)[kMaxGroupNameLen], victorios::types::StringView src) noexcept
    {
        size_t i = 0U;
        for (; (i < src.size()) && ((i + 1U) < kMaxGroupNameLen); ++i)
            dst[i] = src[i];
        dst[i] = '\0';
    }

    /// @brief Trim leading and trailing ASCII spaces, tabs, and carriage returns.
    /// @param sv Input slice.
    /// @return Trimmed view slice.
    static constexpr victorios::types::StringView trim(victorios::types::StringView sv) noexcept
    {
        size_t start = 0U;
        size_t end   = sv.size();
        while ((start < end) && ((sv[start] == ' ') || (sv[start] == '\t') || (sv[start] == '\r')))
            ++start;
        while ((end > start) && ((sv[end - 1U] == ' ') || (sv[end - 1U] == '\t') || (sv[end - 1U] == '\r')))
            --end;
        return victorios::types::StringView(sv.data() + start, end - start);
    }

    /// @brief Compare two `StringView` slices for byte equality.
    /// @param a First slice.
    /// @param b Second slice.
    /// @return True when equal.
    static constexpr bool equals(victorios::types::StringView a, victorios::types::StringView b) noexcept
    {
        if (a.size() != b.size())
            return false;
        for (size_t i = 0U; i < a.size(); ++i) {
            if (a[i] != b[i])
                return false;
        }
        return true;
    }

    /// @brief Compare a `StringView` against a literal string prefix.
    /// @param sv Source slice.
    /// @param prefix Literal prefix.
    /// @return True when `sv` starts with `prefix`.
    static constexpr bool startsWith(victorios::types::StringView sv, const char* prefix) noexcept
    {
        const size_t pLen = viewLen(prefix);
        if (sv.size() < pLen)
            return false;
        for (size_t i = 0U; i < pLen; ++i) {
            if (sv[i] != prefix[i])
                return false;
        }
        return true;
    }

    /// @brief Parse a boolean keyword (`true`/`false`/`1`/`0`).
    /// @param val Trimmed value slice.
    /// @param out Output boolean value.
    /// @return True on valid boolean syntax.
    static constexpr bool parseBool(victorios::types::StringView val, bool& out) noexcept
    {
        if (equals(val, victorios::types::StringView("true", 4U))
            || equals(val, victorios::types::StringView("1", 1U))) {
            out = true;
            return true;
        }
        if (equals(val, victorios::types::StringView("false", 5U))
            || equals(val, victorios::types::StringView("0", 1U))) {
            out = false;
            return true;
        }
        return false;
    }

    /// @brief Parse an unsigned decimal integer bounded by `maxVal`.
    /// @param val Trimmed value slice.
    /// @param maxVal Inclusive upper bound.
    /// @param out Output integer value.
    /// @return True when non-empty, decimal digits only, and within `maxVal`.
    static constexpr bool parseU64(victorios::types::StringView val, uint64_t maxVal, uint64_t& out) noexcept
    {
        if (val.empty())
            return false;
        uint64_t acc = 0ULL;
        for (size_t i = 0U; i < val.size(); ++i) {
            const char ch = val[i];
            if ((ch < '0') || (ch > '9'))
                return false;
            const uint64_t digit
                = static_cast<uint64_t>(static_cast<unsigned char>(ch) - static_cast<unsigned char>('0'));
            if ((digit > maxVal) || (acc > ((maxVal - digit) / 10ULL)))
                return false;
            acc = (acc * 10ULL) + digit;
        }
        out = acc;
        return true;
    }

    /// @brief Locate or allocate a group entry matching `name` inside `cfg`.
    /// @param cfg Mutable candidate configuration.
    /// @param name Group name slice.
    /// @return Index in `[0, kMaxRedundancyGroups)`, or `kMaxRedundancyGroups` when invalid or full.
    static constexpr size_t findOrAddGroup(RedundancyRuntimeConfig& cfg, victorios::types::StringView name) noexcept
    {
        if (name.empty() || (name.size() >= kMaxGroupNameLen))
            return kMaxRedundancyGroups;
        for (size_t i = 0U; i < cfg.groupCount; ++i) {
            const victorios::types::StringView existing(cfg.groups[i].name, viewLen(cfg.groups[i].name));
            if (equals(existing, name))
                return i;
        }
        if (cfg.groupCount >= kMaxRedundancyGroups)
            return kMaxRedundancyGroups;
        const size_t idx = cfg.groupCount++;
        copyName(cfg.groups[idx].name, name);
        cfg.groups[idx].heartbeatTimeoutTicks = cfg.defaultHeartbeatTicks;
        cfg.groups[idx].inflightTimeoutTicks  = cfg.defaultInflightTicks;
        cfg.groups[idx].autoCutoverOnEdacUe   = true;
        cfg.groups[idx].distinctCpuAffinity   = true;
        cfg.groups[idx].enabled               = true;
        return idx;
    }

    /// @brief Apply one integer field assignment under `group.<name>.<field>`.
    /// @param spec Target group specification.
    /// @param field Field key slice.
    /// @param val Trimmed value slice.
    /// @return True when recognised and within range.
    static constexpr bool applyGroupIntField(
        RedundancyGroupSpec& spec, victorios::types::StringView field, victorios::types::StringView val) noexcept
    {
        uint64_t num = 0ULL;
        if (equals(field, victorios::types::StringView("voters", 6U))) {
            const bool ok = parseU64(val, kMaxRedundancyReplicas, num);
            spec.voters   = ok ? static_cast<uint8_t>(num) : spec.voters;
            return ok;
        }
        if (equals(field, victorios::types::StringView("quorum", 6U))) {
            const bool ok = parseU64(val, kMaxRedundancyReplicas, num);
            spec.quorum   = ok ? static_cast<uint8_t>(num) : spec.quorum;
            return ok;
        }
        if (equals(field, victorios::types::StringView("standbys", 8U))) {
            const bool ok = parseU64(val, kMaxRedundancyReplicas - 1U, num);
            spec.standbys = ok ? static_cast<uint8_t>(num) : spec.standbys;
            return ok;
        }
        return applyGroupIdOrTickField(spec, field, val);
    }

    /// @brief Apply `service_id` or `heartbeat_ticks` integer fields under `group.<name>`.
    /// @param spec Target group specification.
    /// @param field Field key slice.
    /// @param val Trimmed value slice.
    /// @return True when recognised and within range.
    static constexpr bool applyGroupIdOrTickField(
        RedundancyGroupSpec& spec, victorios::types::StringView field, victorios::types::StringView val) noexcept
    {
        uint64_t num = 0ULL;
        if (equals(field, victorios::types::StringView("service_id", 10U))) {
            const bool ok  = parseU64(val, 65535ULL, num) && (num != 0ULL);
            spec.serviceId = ok ? static_cast<uint32_t>(num) : spec.serviceId;
            return ok;
        }
        if (equals(field, victorios::types::StringView("heartbeat_ticks", 15U))) {
            const bool ok              = parseU64(val, 1000000ULL, num) && (num != 0ULL);
            spec.heartbeatTimeoutTicks = ok ? num : spec.heartbeatTimeoutTicks;
            return ok;
        }
        if (equals(field, victorios::types::StringView("inflight_ticks", 14U))) {
            const bool ok                  = parseU64(val, 1000000ULL, num);
            spec.inflightTimeoutTicks      = ok ? num : spec.inflightTimeoutTicks;
            spec.inflightTimeoutConfigured = ok ? true : spec.inflightTimeoutConfigured;
            return ok;
        }
        return false;
    }

    /// @brief Apply one boolean field assignment under `group.<name>.<field>`.
    /// @param spec Target group specification.
    /// @param field Field key slice.
    /// @param val Trimmed value slice.
    /// @return True when recognised and valid.
    static constexpr bool applyGroupBoolField(
        RedundancyGroupSpec& spec, victorios::types::StringView field, victorios::types::StringView val) noexcept
    {
        bool flag = false;
        if (!parseBool(val, flag))
            return false;
        if (equals(field, victorios::types::StringView("simplex", 7U))) {
            spec.simplexFallback = flag;
            return true;
        }
        if (equals(field, victorios::types::StringView("edac_ue_cutover", 15U))) {
            spec.autoCutoverOnEdacUe = flag;
            return true;
        }
        if (equals(field, victorios::types::StringView("distinct_cpu", 12U))) {
            spec.distinctCpuAffinity = flag;
            return true;
        }
        return false;
    }

    /// @brief Apply one `group.<name>.<field> = <val>` line.
    /// @param key Full trimmed key slice starting with `"group."`.
    /// @param val Trimmed value slice.
    /// @param cfg Candidate configuration updated in place.
    /// @return True when valid.
    static constexpr bool applyGroupKey(
        victorios::types::StringView key, victorios::types::StringView val, RedundancyRuntimeConfig& cfg) noexcept
    {
        const victorios::types::StringView rest(key.data() + 6U, key.size() - 6U);
        size_t dot = rest.size();
        for (size_t i = 0U; i < rest.size(); ++i) {
            if (rest[i] == '.')
                dot = i;
        }
        if ((dot == 0U) || ((dot + 1U) >= rest.size()))
            return false;
        const victorios::types::StringView gName(rest.data(), dot);
        const victorios::types::StringView field(rest.data() + dot + 1U, rest.size() - dot - 1U);
        const size_t idx = findOrAddGroup(cfg, gName);
        if (idx >= kMaxRedundancyGroups)
            return false;
        if (applyGroupIntField(cfg.groups[idx], field, val))
            return true;
        return applyGroupBoolField(cfg.groups[idx], field, val);
    }

    /// @brief Apply one trimmed key-value assignment to `cfg`.
    /// @param key Trimmed key slice.
    /// @param val Trimmed value slice.
    /// @param cfg Candidate configuration updated in place.
    /// @return True when recognised and valid.
    static constexpr bool applyKeyValue(
        victorios::types::StringView key, victorios::types::StringView val, RedundancyRuntimeConfig& cfg) noexcept
    {
        if (equals(key, victorios::types::StringView("redundancy.enabled", 18U))) {
            return parseBool(val, cfg.enabled);
        }
        if (equals(key, victorios::types::StringView("redundancy.default_heartbeat_ticks", 34U))) {
            uint64_t num = 0ULL;
            if (!parseU64(val, 1000000ULL, num) || (num == 0ULL))
                return false;
            cfg.defaultHeartbeatTicks = num;
            return true;
        }
        if (equals(key, victorios::types::StringView("redundancy.default_inflight_ticks", 33U))) {
            uint64_t num = 0ULL;
            if (!parseU64(val, 1000000ULL, num))
                return false;
            cfg.defaultInflightTicks = num;
            return true;
        }
        if (startsWith(key, "group."))
            return applyGroupKey(key, val, cfg);
        return false;
    }

    /// @brief Parse all lines inside `text`.
    /// @param text Raw configuration byte span.
    /// @param cfg Candidate configuration updated in place.
    /// @return True when every non-comment line is valid.
    static constexpr bool parseLines(victorios::types::Span<const uint8_t> text, RedundancyRuntimeConfig& cfg) noexcept
    {
        size_t pos = 0U;
        while (pos < text.size()) {
            size_t end = pos;
            while ((end < text.size()) && (text[end] != static_cast<uint8_t>('\n')))
                ++end;
            const victorios::types::StringView line = trim(victorios::types::StringView(
                static_cast<const char*>(static_cast<const void*>(text.data() + pos)), end - pos));
            pos                                     = end < text.size() ? (end + 1U) : end;
            if (line.empty() || (line[0] == '#'))
                continue;
            if (!parseSingleLine(line, cfg))
                return false;
        }
        return true;
    }

    /// @brief Split one trimmed non-empty line on `'='` and apply its assignment.
    /// @param line Trimmed line slice.
    /// @param cfg Candidate configuration updated in place.
    /// @return True when line contains a valid key-value pair.
    static constexpr bool parseSingleLine(victorios::types::StringView line, RedundancyRuntimeConfig& cfg) noexcept
    {
        size_t eq = line.size();
        for (size_t i = 0U; i < line.size(); ++i) {
            if (line[i] == '=') {
                eq = i;
                break;
            }
        }
        if ((eq == 0U) || ((eq + 1U) >= line.size()))
            return false;
        const victorios::types::StringView key = trim(victorios::types::StringView(line.data(), eq));
        const victorios::types::StringView val
            = trim(victorios::types::StringView(line.data() + eq + 1U, line.size() - eq - 1U));
        return applyKeyValue(key, val, cfg);
    }

    /// @brief Validate every parsed group tuple and clamp to `caps`.
    /// @param cfg Candidate configuration finalised in place.
    /// @param caps Active build capability ceilings.
    /// @return True when every group has a valid service ID and `(V, K, S)` tuple.
    static constexpr bool finalizeGroups(RedundancyRuntimeConfig& cfg, RedundancyBuildCaps caps) noexcept
    {
        if (!caps.enabled)
            cfg.enabled = false;
        for (size_t i = 0U; i < cfg.groupCount; ++i) {
            RedundancyGroupSpec& g = cfg.groups[i];
            if ((g.serviceId == 0U) || !isValidTuple(g.voters, g.quorum, g.standbys))
                return false;
            if (g.heartbeatTimeoutTicks == 0ULL)
                g.heartbeatTimeoutTicks = cfg.defaultHeartbeatTicks;
            if (!g.inflightTimeoutConfigured)
                g.inflightTimeoutTicks = cfg.defaultInflightTicks;
            g = clampSpec(g, caps);
        }
        return true;
    }
};

/// @brief Derive redundancy capability ceilings for a unified deployment posture preset.
/// @param posture Target posture identifier.
/// @return Capability descriptor aligned with the preset defaults.
/// @satisfies VICTORIOS-POSTURE-001-03
constexpr RedundancyBuildCaps buildCapsForPosture(PostureId posture) noexcept
{
    switch (posture) {
    case PostureId::Workstation:
        return RedundancyBuildCaps { false, false, false, false };
    case PostureId::AgingHomelab:
    case PostureId::InternetService:
        return RedundancyBuildCaps { true, true, false, true };
    case PostureId::CriticalInfrastructure:
        return RedundancyBuildCaps { true, true, true, true };
    case PostureId::Custom:
        return defaultRedundancyBuildCaps();
    default:
        return defaultRedundancyBuildCaps();
    }
}

/// @brief Derive default `(V, K, S)` redundancy configuration for a deployment posture preset.
/// @param posture Target posture identifier.
/// @param caps Active compile-time redundancy capability ceilings.
/// @return Default redundancy runtime configuration clamped to `caps`.
/// @satisfies VICTORIOS-POSTURE-001-03
constexpr RedundancyRuntimeConfig defaultRedundancyForPosture(PostureId posture, RedundancyBuildCaps caps) noexcept
{
    const RedundancyBuildCaps presetCaps = buildCapsForPosture(posture);
    const RedundancyBuildCaps effective {
        .enabled       = caps.enabled && presetCaps.enabled,
        .allowLockstep = caps.allowLockstep && presetCaps.allowLockstep,
        .allowTmr      = caps.allowTmr && presetCaps.allowTmr,
        .allowSimplex  = caps.allowSimplex && presetCaps.allowSimplex,
    };
    return RedundancyConfigParser::defaultConfig(effective);
}

} // namespace victorios::sys
