#pragma once

#include "victorios/sys/SecurityPosture.hpp"

#include <stddef.h>
#include <stdint.h>

/// @brief Default-deny stateful packet filter (`PF`), bogon filtering, and token-bucket rate limiting.
namespace victorios::net {

/// @brief Maximum rules and tracked stateful flows in `NetFilter`.
/// @satisfies VICTORIOS-FW-002-01
inline constexpr size_t kPfMaxRules = 32U;
/// @brief Maximum tracked stateful flow entries in `NetFilter`.
/// @satisfies VICTORIOS-FW-002-01
inline constexpr size_t kPfMaxFlows = 64U;

/// @brief Packet-filter verdict returned by `evaluatePacketFilter`.
/// @satisfies VICTORIOS-FW-002-01
enum class PfAction : uint8_t {
    /// @brief Permit packet forwarding or delivery.
    Allow = 0U,
    /// @brief Drop packet silently.
    Drop = 1U,
    /// @brief Drop packet due to per-source token-bucket exhaustion.
    RateLimitDrop = 2U
};

/// @brief Declarative pinhole rule matching protocol, direction, and port.
/// @satisfies VICTORIOS-FW-002-01
struct PfRule {
    /// @brief Transport protocol (`6=TCP`, `17=UDP`, `0=any`).
    uint8_t protocol { 0U };
    /// @brief True for inbound `WAN` traffic, false for outbound traffic.
    bool inbound { false };
    /// @brief Matched destination port (`0=any`).
    uint16_t dstPort { 0U };
    /// @brief True when rule is active.
    bool active { false };
};

/// @brief Tracked stateful flow tuple permitting established return traffic.
/// @satisfies VICTORIOS-FW-002-01
struct PfFlowEntry {
    /// @brief Flow initiator IPv4 address (host byte order).
    uint32_t srcIp { 0U };
    /// @brief Flow responder IPv4 address (host byte order).
    uint32_t dstIp { 0U };
    /// @brief Initiator transport port.
    uint16_t srcPort { 0U };
    /// @brief Responder transport port.
    uint16_t dstPort { 0U };
    /// @brief Transport protocol (`6=TCP`, `17=UDP`).
    uint8_t protocol { 0U };
    /// @brief True when this slot holds an active flow.
    bool active { false };
};

/// @brief Per-source token bucket policing packet bursts.
/// @satisfies VICTORIOS-FW-002-01
struct TokenBucket {
    /// @brief Remaining burst tokens.
    uint32_t tokens { 64U };
    /// @brief Maximum token capacity.
    uint32_t capacity { 64U };
    /// @brief Tick timestamp of the last refill.
    uint64_t lastTick { 0ULL };

    /// @brief Consume one token after refilling `nowTick - lastTick` tokens.
    /// @param nowTick Current monotonic tick count.
    /// @return True when permitted, or false when exhausted.
    constexpr bool consume(uint64_t nowTick) noexcept
    {
        if (nowTick > lastTick) {
            const uint64_t delta  = nowTick - lastTick;
            const uint64_t refill = (delta > capacity) ? static_cast<uint64_t>(capacity) : delta;
            const uint64_t total  = static_cast<uint64_t>(tokens) + refill;
            tokens                = (total > capacity) ? capacity : static_cast<uint32_t>(total);
            lastTick              = nowTick;
        }
        if (tokens == 0U) {
            return false;
        }
        --tokens;
        return true;
    }
};

/// @brief Packet-filter descriptor and state table evaluated per frame.
/// @satisfies VICTORIOS-FW-002-01
struct PfState {
    /// @brief Active default filtering mode derived from posture.
    victorios::sys::FirewallDefaultMode mode { victorios::sys::FirewallDefaultMode::ManifestDefaultDeny };
    /// @brief Pinhole rule array.
    PfRule rules[kPfMaxRules] {};
    /// @brief Active stateful flow array.
    PfFlowEntry flows[kPfMaxFlows] {};
    /// @brief Shared rate-limit bucket for unestablished inbound packets.
    TokenBucket inboundBucket {};
    /// @brief Count of dropped packets for diagnostics.
    uint64_t dropCount { 0ULL };

    /// @brief Return true when `srcIp` and `dstIp` match an established bidirectional flow.
    /// @param srcIp Packet source IPv4.
    /// @param dstIp Packet destination IPv4.
    /// @param ports Packed `(srcPort << 16) | dstPort`.
    /// @param proto Transport protocol number.
    /// @return True on established state match.
    constexpr bool matchesFlow(uint32_t srcIp, uint32_t dstIp, uint32_t ports, uint8_t proto) const noexcept
    {
        const uint16_t sp = static_cast<uint16_t>(ports >> 16U);
        const uint16_t dp = static_cast<uint16_t>(ports & 0xFFFFU);
        for (size_t i = 0U; i < kPfMaxFlows; ++i) {
            const PfFlowEntry& f = flows[i];
            if (!f.active || (f.protocol != proto)) {
                continue;
            }
            const bool fwd = (f.srcIp == srcIp) && (f.dstIp == dstIp) && (f.srcPort == sp) && (f.dstPort == dp);
            const bool rev = (f.srcIp == dstIp) && (f.dstIp == srcIp) && (f.srcPort == dp) && (f.dstPort == sp);
            if (fwd || rev) {
                return true;
            }
        }
        return false;
    }

    /// @brief Insert or reuse one bounded flow slot for an allowed outbound packet.
    /// @param srcIp Initiator source IPv4.
    /// @param dstIp Responder destination IPv4.
    /// @param ports Packed `(srcPort << 16) | dstPort`.
    /// @param proto Transport protocol number.
    constexpr void recordFlow(uint32_t srcIp, uint32_t dstIp, uint32_t ports, uint8_t proto) noexcept
    {
        if (matchesFlow(srcIp, dstIp, ports, proto)) {
            return;
        }
        const uint16_t sp = static_cast<uint16_t>(ports >> 16U);
        const uint16_t dp = static_cast<uint16_t>(ports & 0xFFFFU);
        for (size_t i = 0U; i < kPfMaxFlows; ++i) {
            if (!flows[i].active) {
                flows[i] = PfFlowEntry { srcIp, dstIp, sp, dp, proto, true };
                return;
            }
        }
    }

    /// @brief Return true when any active pinhole rule matches `(inbound, proto, dstPort)`.
    /// @param inbound True for inbound direction.
    /// @param proto Transport protocol number.
    /// @param dstPort Destination transport port.
    /// @return True on pinhole hit.
    constexpr bool matchesRule(bool inbound, uint8_t proto, uint16_t dstPort) const noexcept
    {
        for (size_t i = 0U; i < kPfMaxRules; ++i) {
            const PfRule& r = rules[i];
            if (!r.active || (r.inbound != inbound)) {
                continue;
            }
            const bool protoOk = (r.protocol == 0U) || (r.protocol == proto);
            const bool portOk  = (r.dstPort == 0U) || (r.dstPort == dstPort);
            if (protoOk && portOk) {
                return true;
            }
        }
        return false;
    }
};

/// @brief Reject bogon, multicast, unspecified, or loopback-spoofed `WAN` source addresses.
/// @param srcIp Source IPv4 address in host byte order.
/// @param inbound True when arriving from an external `WAN` interface.
/// @return True when the source address is a bogon or spoofed packet to drop.
/// @satisfies VICTORIOS-FW-002-01
constexpr bool isBogonOrSpoofed(uint32_t srcIp, bool inbound) noexcept
{
    const uint32_t top = (srcIp >> 24U) & 0xFFU;
    if ((top == 0U) || (top >= 224U)) {
        return true;
    }
    if (inbound && (top == 127U)) {
        return true;
    }
    return false;
}

/// @brief Register one manifest pinhole rule inside `state`.
/// @param state Mutable packet-filter state table.
/// @param rule Pinhole rule to activate.
/// @return True when added cleanly, or false when table is full.
/// @satisfies VICTORIOS-FW-002-01
constexpr bool bindManifestPinhole(PfState& state, const PfRule& rule) noexcept
{
    for (size_t i = 0U; i < kPfMaxRules; ++i) {
        if (!state.rules[i].active) {
            state.rules[i]        = rule;
            state.rules[i].active = true;
            return true;
        }
    }
    return false;
}

/// @brief Evaluate one IPv4 packet against default-deny stateful `PF` policy.
/// @param state Mutable packet-filter state table.
/// @param srcDst Packed source/destination metadata (`srcDst[0]=srcIp`, `srcDst[1]=dstIp`, `srcDst[2]=ports`).
/// @param proto Transport protocol (`6=TCP`, `17=UDP`).
/// @param inbound True for inbound `WAN` packet, false for outbound packet.
/// @param nowTick Current monotonic tick count.
/// @return `PfAction` verdict (`Allow`, `Drop`, or `RateLimitDrop`).
/// @satisfies VICTORIOS-FW-002-01
constexpr PfAction evaluatePacketFilter(
    PfState& state, const uint32_t srcDst[3], uint8_t proto, bool inbound, uint64_t nowTick) noexcept
{
    if (srcDst == nullptr) {
        state.dropCount += 1ULL;
        return PfAction::Drop;
    }
    if (state.mode == victorios::sys::FirewallDefaultMode::Permissive) {
        return PfAction::Allow;
    }
    const uint32_t srcIp = srcDst[0];
    const uint32_t dstIp = srcDst[1];
    const uint32_t ports = srcDst[2];
    if (isBogonOrSpoofed(srcIp, inbound)) {
        state.dropCount += 1ULL;
        return PfAction::Drop;
    }
    if (state.matchesFlow(srcIp, dstIp, ports, proto)) {
        return PfAction::Allow;
    }
    if (inbound && !state.inboundBucket.consume(nowTick)) {
        state.dropCount += 1ULL;
        return PfAction::RateLimitDrop;
    }
    if (!inbound && (state.mode == victorios::sys::FirewallDefaultMode::OutboundStateful)) {
        state.recordFlow(srcIp, dstIp, ports, proto);
        return PfAction::Allow;
    }
    if (state.matchesRule(inbound, proto, static_cast<uint16_t>(ports & 0xFFFFU))) {
        state.recordFlow(srcIp, dstIp, ports, proto);
        return PfAction::Allow;
    }
    state.dropCount += 1ULL;
    return PfAction::Drop;
}

} // namespace victorios::net
