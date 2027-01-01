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
/// @brief Idle timeout in monotonic ticks before a tracked flow expires.
/// @satisfies VICTORIOS-FW-002-03
inline constexpr uint64_t kPfFlowTtlTicks = 30000ULL;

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
    /// @brief Monotonic tick timestamp of the latest packet matching this flow.
    uint64_t lastSeenTick { 0ULL };

    /// @brief Return true when this active flow entry exceeded `kPfFlowTtlTicks`.
    /// @param nowTick Current monotonic tick count (`0` disables expiry).
    /// @return True when stale and eligible for reclamation.
    constexpr bool isExpired(uint64_t nowTick) const noexcept
    {
        return (nowTick != 0ULL) && (lastSeenTick != 0ULL) && (nowTick > lastSeenTick)
            && ((nowTick - lastSeenTick) > kPfFlowTtlTicks);
    }

    /// @brief Return true when this entry matches either direction of the 5-tuple.
    /// @param sIp Packet source IPv4 address.
    /// @param dIp Packet destination IPv4 address.
    /// @param ports Packed `(srcPort << 16) | dstPort`.
    /// @param proto Transport protocol number.
    /// @return True on forward or reverse match.
    constexpr bool matchesTuple(uint32_t sIp, uint32_t dIp, uint32_t ports, uint8_t proto) const noexcept
    {
        if (!active || (protocol != proto)) {
            return false;
        }
        const uint16_t sp = static_cast<uint16_t>(ports >> 16U);
        const uint16_t dp = static_cast<uint16_t>(ports & 0xFFFFU);
        const bool fwd    = (srcIp == sIp) && (dstIp == dIp) && (srcPort == sp) && (dstPort == dp);
        const bool rev    = (srcIp == dIp) && (dstIp == sIp) && (srcPort == dp) && (dstPort == sp);
        return fwd || rev;
    }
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
    /// @param nowTick Current monotonic tick count (`0` skips expiry checks).
    /// @return True on established state match.
    constexpr bool matchesFlow(
        uint32_t srcIp, uint32_t dstIp, uint32_t ports, uint8_t proto, uint64_t nowTick = 0ULL) const noexcept
    {
        for (size_t i = 0U; i < kPfMaxFlows; ++i) {
            if (flows[i].matchesTuple(srcIp, dstIp, ports, proto) && !flows[i].isExpired(nowTick)) {
                return true;
            }
        }
        return false;
    }

    /// @brief Refresh `lastSeenTick` and return true when an unexpired bidirectional flow matches.
    /// @param srcIp Packet source IPv4.
    /// @param dstIp Packet destination IPv4.
    /// @param ports Packed `(srcPort << 16) | dstPort`.
    /// @param proto Transport protocol number.
    /// @param nowTick Current monotonic tick count.
    /// @return True on active flow hit.
    constexpr bool touchFlow(uint32_t srcIp, uint32_t dstIp, uint32_t ports, uint8_t proto, uint64_t nowTick) noexcept
    {
        for (size_t i = 0U; i < kPfMaxFlows; ++i) {
            if (!flows[i].matchesTuple(srcIp, dstIp, ports, proto)) {
                continue;
            }
            if (flows[i].isExpired(nowTick)) {
                flows[i].active = false;
                continue;
            }
            flows[i].lastSeenTick = nowTick;
            return true;
        }
        return false;
    }

    /// @brief Remove a matching bidirectional flow entry (for TCP `FIN`/`RST` teardown).
    /// @param srcIp Packet source IPv4.
    /// @param dstIp Packet destination IPv4.
    /// @param ports Packed `(srcPort << 16) | dstPort`.
    /// @param proto Transport protocol number.
    /// @return True when a matching flow slot was cleared.
    constexpr bool removeFlow(uint32_t srcIp, uint32_t dstIp, uint32_t ports, uint8_t proto) noexcept
    {
        for (size_t i = 0U; i < kPfMaxFlows; ++i) {
            if (flows[i].matchesTuple(srcIp, dstIp, ports, proto)) {
                flows[i].srcIp        = 0U;
                flows[i].dstIp        = 0U;
                flows[i].srcPort      = 0U;
                flows[i].dstPort      = 0U;
                flows[i].protocol     = 0U;
                flows[i].active       = false;
                flows[i].lastSeenTick = 0ULL;
                return true;
            }
        }
        return false;
    }

    /// @brief Insert or reuse one bounded flow slot for an allowed packet, evicting expired or oldest entries.
    /// @param srcIp Initiator source IPv4.
    /// @param dstIp Responder destination IPv4.
    /// @param ports Packed `(srcPort << 16) | dstPort`.
    /// @param proto Transport protocol number.
    /// @param nowTick Current monotonic tick count.
    constexpr void recordFlow(
        uint32_t srcIp, uint32_t dstIp, uint32_t ports, uint8_t proto, uint64_t nowTick = 0ULL) noexcept
    {
        if (touchFlow(srcIp, dstIp, ports, proto, nowTick)) {
            return;
        }
        const uint16_t sp = static_cast<uint16_t>(ports >> 16U);
        const uint16_t dp = static_cast<uint16_t>(ports & 0xFFFFU);
        size_t victim     = 0U;
        for (size_t i = 0U; i < kPfMaxFlows; ++i) {
            if (!flows[i].active || flows[i].isExpired(nowTick)) {
                victim = i;
                break;
            }
            if (flows[i].lastSeenTick < flows[victim].lastSeenTick) {
                victim = i;
            }
        }
        PfFlowEntry& slot = flows[victim];
        slot.srcIp        = srcIp;
        slot.dstIp        = dstIp;
        slot.srcPort      = sp;
        slot.dstPort      = dp;
        slot.protocol     = proto;
        slot.active       = true;
        slot.lastSeenTick = nowTick;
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
/// @satisfies VICTORIOS-FW-002-03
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
/// @satisfies VICTORIOS-FW-002-03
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
/// @satisfies VICTORIOS-FW-002-03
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
    if ((proto != 6U) && (proto != 17U)) {
        state.dropCount += 1ULL;
        return PfAction::Drop;
    }
    const uint32_t srcIp = srcDst[0];
    const uint32_t dstIp = srcDst[1];
    const uint32_t ports = srcDst[2];
    if (isBogonOrSpoofed(srcIp, inbound)) {
        state.dropCount += 1ULL;
        return PfAction::Drop;
    }
    if (state.touchFlow(srcIp, dstIp, ports, proto, nowTick)) {
        return PfAction::Allow;
    }
    if (inbound && !state.inboundBucket.consume(nowTick)) {
        state.dropCount += 1ULL;
        return PfAction::RateLimitDrop;
    }
    if (!inbound && (state.mode == victorios::sys::FirewallDefaultMode::OutboundStateful)) {
        state.recordFlow(srcIp, dstIp, ports, proto, nowTick);
        return PfAction::Allow;
    }
    if (state.matchesRule(inbound, proto, static_cast<uint16_t>(ports & 0xFFFFU))) {
        state.recordFlow(srcIp, dstIp, ports, proto, nowTick);
        return PfAction::Allow;
    }
    state.dropCount += 1ULL;
    return PfAction::Drop;
}

} // namespace victorios::net
