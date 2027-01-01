#include "victorios/net/NetFilter.hpp"
#include "victorios/net/SocketCapPolicy.hpp"

#include <stddef.h>
#include <stdint.h>

namespace victorios::net {

namespace {

/// @brief Singleton stateful packet-filter state owned by `net.elf`.
/// @return Mutable reference to the singleton stateful packet-filter table.
/// @satisfies VICTORIOS-FW-002-02
PfState& serverPfState() noexcept
{
    static PfState state {};
    static bool initialized = false;
    if (!initialized) {
        state.mode  = victorios::sys::SecurityPostureParser::compileTimePolicy().firewallMode;
        initialized = true;
    }
    return state;
}

/// @brief Read one big-endian 16-bit integer from raw frame bytes.
/// @param frame Source frame span.
/// @param off Byte offset inside `frame`.
/// @return Decoded 16-bit host-order value.
/// @satisfies VICTORIOS-FW-002-02
uint16_t readBe16(victorios::types::Span<const uint8_t> frame, size_t off) noexcept
{
    return static_cast<uint16_t>(
        (static_cast<unsigned int>(frame[off]) << 8U) | static_cast<unsigned int>(frame[off + 1U]));
}

/// @brief Read one big-endian 32-bit integer from raw frame bytes.
/// @param frame Source frame span.
/// @param off Byte offset inside `frame`.
/// @return Decoded 32-bit host-order value.
/// @satisfies VICTORIOS-FW-002-02
uint32_t readBe32(victorios::types::Span<const uint8_t> frame, size_t off) noexcept
{
    return (static_cast<uint32_t>(frame[off]) << 24U) | (static_cast<uint32_t>(frame[off + 1U]) << 16U)
        | (static_cast<uint32_t>(frame[off + 2U]) << 8U) | static_cast<uint32_t>(frame[off + 3U]);
}

} // namespace

/// @brief Bind a manifest-authorised socket pinhole rule into `net.elf`'s active `NetFilter`.
/// @param protocol Transport protocol (`6=TCP`, `17=UDP`).
/// @param inbound True for inbound listener pinhole, false for outbound egress pinhole.
/// @param dstPort Target port (`0` for wildcard).
/// @return True when registered cleanly.
/// @satisfies VICTORIOS-FW-002-02
bool registerSocketPinhole(uint8_t protocol, bool inbound, uint16_t dstPort) noexcept
{
    const PfRule rule { protocol, inbound, dstPort, true };
    return bindManifestPinhole(serverPfState(), rule);
}

/// @brief Remove matching pinhole rules when a confined socket or process closes.
/// @param protocol Transport protocol (`6=TCP`, `17=UDP`).
/// @param inbound True for inbound listener pinhole.
/// @param dstPort Target port to revoke.
/// @return Count of removed pinhole slots.
/// @satisfies VICTORIOS-FW-002-02
uint32_t removeSocketPinhole(uint8_t protocol, bool inbound, uint16_t dstPort) noexcept
{
    PfState& state   = serverPfState();
    uint32_t removed = 0U;
    for (size_t i = 0U; i < kPfMaxRules; ++i) {
        PfRule& r = state.rules[i];
        if (r.active && (r.protocol == protocol) && (r.inbound == inbound) && (r.dstPort == dstPort)) {
            r.active = false;
            ++removed;
        }
    }
    return removed;
}

/// @brief Check whether a packet flow complies with both `SocketCapTable` and stateful `NetFilter`.
/// @param caps Caller socket capability table.
/// @param srcDst Packed metadata (`srcIp`, `dstIp`, `(srcPort << 16) | dstPort`).
/// @param proto Transport protocol (`6=TCP`, `17=UDP`).
/// @param inbound True for inbound `WAN` packet.
/// @param nowTick Current monotonic tick count.
/// @return True when both manifest capability and `NetFilter` permit the flow.
/// @satisfies VICTORIOS-FW-002-02
bool checkSocketCapFlow(
    const SocketCapTable& caps, const uint32_t srcDst[3], uint8_t proto, bool inbound, uint64_t nowTick) noexcept
{
    if (srcDst == nullptr) {
        return false;
    }
    const uint8_t capProto = (proto == 6U) ? uint8_t { 1U } : uint8_t { 2U };
    const uint16_t dstPort = static_cast<uint16_t>(srcDst[2] & 0xFFFFU);
    const bool capOk       = inbound ? allowSocketBind(caps, capProto, srcDst[1], dstPort)
                                     : allowSocketConnect(caps, capProto, srcDst[1], dstPort);
    if (!capOk) {
        return false;
    }
    return evaluatePacketFilter(serverPfState(), srcDst, proto, inbound, nowTick) == PfAction::Allow;
}

/// @brief Filter one live Ethernet frame through `net.elf`'s posture-configured `NetFilter`.
/// @param frame Raw Ethernet frame bytes.
/// @param inbound True for frames received from hardware, false for outbound transmissions.
/// @param nowTick Current monotonic tick count.
/// @return True when permitted, or false to drop the frame.
/// @satisfies VICTORIOS-FW-002-02
bool filterNicEthernetFrame(victorios::types::Span<const uint8_t> frame, bool inbound, uint64_t nowTick) noexcept
{
    PfState& pf = serverPfState();
    if (pf.mode == victorios::sys::FirewallDefaultMode::Permissive) {
        return true;
    }
    if (frame.size() < 14U) {
        return false;
    }
    const uint16_t etherType = readBe16(frame, 12U);
    if (etherType == 0x0806U) {
        return true;
    }
    if ((etherType != 0x0800U) || (frame.size() < 34U) || ((static_cast<unsigned int>(frame[14]) >> 4U) != 4U)) {
        return false;
    }
    const size_t ihl = static_cast<size_t>(frame[14] & 0x0FU) * 4U;
    if ((ihl < 20U) || (frame.size() < (14U + ihl))) {
        return false;
    }
    const uint32_t srcIp = readBe32(frame, 26U);
    if (isBogonOrSpoofed(srcIp, inbound)) {
        pf.dropCount += 1ULL;
        return false;
    }
    const uint8_t proto = frame[23];
    if (proto == 1U) {
        return pf.mode == victorios::sys::FirewallDefaultMode::OutboundStateful;
    }
    if (frame.size() < (14U + ihl + 4U)) {
        return false;
    }
    const uint32_t ports = (static_cast<uint32_t>(readBe16(frame, 14U + ihl)) << 16U)
        | static_cast<uint32_t>(readBe16(frame, 14U + ihl + 2U));
    const uint32_t srcDst[3] = { srcIp, readBe32(frame, 30U), ports };
    return evaluatePacketFilter(pf, srcDst, proto, inbound, nowTick) == PfAction::Allow;
}

} // namespace victorios::net
