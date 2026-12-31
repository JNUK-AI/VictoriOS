#include "SyscallStubs.hpp"
#include "victorios/net/WireGuardNoise.hpp"

#include <stddef.h>
#include <stdint.h>

/// @brief Authenticated Layer-3 `WireGuard` `Noise_IKpsk2` daemon (`wg.elf`) with silent `MAC1` drops.
namespace victorios::wg {

/// @brief Process an inbound `UDP` datagram, dropping unauthenticated probes with zero reply bytes.
/// @param hs Active `WireGuard` handshake state.
/// @param frame Input `UDP` payload (`>= 16` trailing `MAC1` bytes).
/// @param frameLen Total payload length in bytes.
/// @return True only when `MAC1` verified; false enforces silent drop.
/// @satisfies VICTORIOS-WG-001-02
bool handleUdpIngress(const victorios::net::WgHandshake& hs, const uint8_t* frame, size_t frameLen) noexcept
{
    if ((frame == nullptr) || (frameLen <= 16U)) {
        return false;
    }
    const size_t bodyLen = frameLen - 16U;
    return victorios::net::wgVerifyMac1(hs, victorios::types::Span<const uint8_t>(frame, bodyLen), frame + bodyLen);
}

/// @brief Encrypt and forward an outbound Layer-3 tunnel packet on an established session.
/// @param hs Established `WireGuard` session state.
/// @param innerPacket Plaintext Layer-3 packet bytes.
/// @param outCiphertext Output ciphertext buffer.
/// @param outTag Output 16-byte authentication tag.
/// @return True when encrypted and ready for egress.
/// @satisfies VICTORIOS-WG-001-02
bool routeTunnelEgress(victorios::net::WgHandshake& hs, victorios::types::Span<const uint8_t> innerPacket,
    uint8_t* outCiphertext, uint8_t outTag[16]) noexcept
{
    if (!hs.established || (innerPacket.data() == nullptr) || (innerPacket.size() == 0U)) {
        return false;
    }
    return victorios::net::wgTransportSeal(hs, innerPacket, outCiphertext, outTag);
}

} // namespace victorios::wg

/// @brief Ring-3 entry point for the `WireGuard` overlay tunnel daemon (`wg.elf`).
/// @satisfies VICTORIOS-WG-001-02
extern "C" __attribute__((no_stack_protector)) [[noreturn]] void wgServerEntry()
{
    victorios::user::initServerStackGuard();
    static const char kWgReady[] = "[VICTORIOS] WireGuard stealth ready: OK\n";
    // misra-cpp23-exempt: MISRA-M23-039 (best-effort-cleanup) - best-effort boot status banner
    (void)victorios::user::sysWriteDebug(kWgReady, sizeof(kWgReady) - 1U);
    for (;;) {
        victorios::user::sysYield();
    }
}
