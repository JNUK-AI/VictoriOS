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
    return state;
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

} // namespace victorios::net
