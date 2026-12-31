#pragma once

#include <stddef.h>
#include <stdint.h>

/// @brief Attenuated socket capability rules enforcing protocol, port, and direction ceilings.
namespace victorios::net {

/// @brief Maximum socket capability rules stored per process table.
/// @satisfies VICTORIOS-MAC-002-03
inline constexpr size_t kMaxSocketCapRules = 16U;

/// @brief Permitted socket traffic direction encoded in `SocketCapRule`.
/// @satisfies VICTORIOS-MAC-002-03
enum class SocketDir : uint8_t {
    /// @brief Inbound listener bind/accept only.
    Inbound = 1U,
    /// @brief Outbound client connect only.
    Outbound = 2U,
    /// @brief Loopback `127.0.0.1` only.
    Loopback = 3U
};

/// @brief Single attenuated socket capability rule.
/// @satisfies VICTORIOS-MAC-002-03
struct SocketCapRule {
    /// @brief Transport protocol (`1=tcp`, `2=udp`).
    uint8_t protocol { 0U };
    /// @brief Traffic direction (`SocketDir`).
    SocketDir direction { SocketDir::Loopback };
    /// @brief Exact permitted port (`1..65535`), or `0` for any port when allowed.
    uint16_t port { 0U };
    /// @brief True when restricted exclusively to `127.0.0.1` (`0x7F000001`).
    bool loopbackOnly { false };
};

/// @brief Bounded per-process socket capability table.
/// @satisfies VICTORIOS-MAC-002-03
struct SocketCapTable {
    /// @brief Declared socket rules.
    SocketCapRule rules[kMaxSocketCapRules] {};
    /// @brief Count of active rules.
    size_t count { 0U };
    /// @brief True once locked against adding new socket capabilities.
    bool locked { false };
};

/// @brief IPv4 loopback address constant (`127.0.0.1` in host byte order).
/// @satisfies VICTORIOS-MAC-002-03
inline constexpr uint32_t kLoopbackIpv4Host = 0x7F000001U;

/// @brief Add one attenuated socket rule before `tbl` is locked.
/// @param tbl Mutable socket capability table.
/// @param rule Rule to append.
/// @return True when valid and appended cleanly.
/// @satisfies VICTORIOS-MAC-002-03
constexpr bool addSocketCapRule(SocketCapTable& tbl, const SocketCapRule& rule) noexcept
{
    if (tbl.locked || (tbl.count >= kMaxSocketCapRules)) {
        return false;
    }
    if ((rule.protocol != 1U) && (rule.protocol != 2U)) {
        return false;
    }
    tbl.rules[tbl.count++] = rule;
    return true;
}

/// @brief Irrevocably lock `tbl` against further socket capability additions.
/// @param tbl Mutable socket capability table.
/// @satisfies VICTORIOS-MAC-002-03
constexpr void lockSocketCapTable(SocketCapTable& tbl) noexcept
{
    tbl.locked = true;
}

/// @brief Check whether creating a socket for `protocol` is allowed by `tbl`.
/// @param tbl Active socket capability table.
/// @param protocol Transport protocol (`1=tcp`, `2=udp`).
/// @return True when unlocked or at least one rule matches `protocol`.
/// @satisfies VICTORIOS-MAC-002-03
constexpr bool allowSocketCreate(const SocketCapTable& tbl, uint8_t protocol) noexcept
{
    if (!tbl.locked) {
        return true;
    }
    for (size_t i = 0U; i < tbl.count; ++i) {
        if (tbl.rules[i].protocol == protocol) {
            return true;
        }
    }
    return false;
}

/// @brief Check whether binding `(protocol, ipv4Host, port)` is permitted by `tbl`.
/// @param tbl Active socket capability table.
/// @param protocol Transport protocol (`1=tcp`, `2=udp`).
/// @param ipv4Host Target IPv4 address in host byte order.
/// @param port Target port number.
/// @return True when permitted.
/// @satisfies VICTORIOS-MAC-002-03
constexpr bool allowSocketBind(const SocketCapTable& tbl, uint8_t protocol, uint32_t ipv4Host, uint16_t port) noexcept
{
    if (!tbl.locked) {
        return true;
    }
    for (size_t i = 0U; i < tbl.count; ++i) {
        const SocketCapRule& r = tbl.rules[i];
        const bool dirOk       = (r.direction == SocketDir::Inbound) || (r.direction == SocketDir::Loopback);
        const bool addrOk      = !r.loopbackOnly || (ipv4Host == kLoopbackIpv4Host);
        const bool portOk      = (r.port == 0U) || (r.port == port);
        if ((r.protocol == protocol) && dirOk && addrOk && portOk) {
            return true;
        }
    }
    return false;
}

/// @brief Check whether connecting `(protocol, ipv4Host, port)` is permitted by `tbl`.
/// @param tbl Active socket capability table.
/// @param protocol Transport protocol (`1=tcp`, `2=udp`).
/// @param ipv4Host Destination IPv4 address in host byte order.
/// @param port Destination port number.
/// @return True when permitted.
/// @satisfies VICTORIOS-MAC-002-03
constexpr bool allowSocketConnect(
    const SocketCapTable& tbl, uint8_t protocol, uint32_t ipv4Host, uint16_t port) noexcept
{
    if (!tbl.locked) {
        return true;
    }
    for (size_t i = 0U; i < tbl.count; ++i) {
        const SocketCapRule& r = tbl.rules[i];
        const bool dirOk       = (r.direction == SocketDir::Outbound) || (r.direction == SocketDir::Loopback);
        const bool addrOk      = !r.loopbackOnly || (ipv4Host == kLoopbackIpv4Host);
        const bool portOk      = (r.port == 0U) || (r.port == port);
        if ((r.protocol == protocol) && dirOk && addrOk && portOk) {
            return true;
        }
    }
    return false;
}

} // namespace victorios::net
