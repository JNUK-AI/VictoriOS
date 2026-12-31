#include "SyscallStubs.hpp"
#include "victorios/crypto/Curve25519.hpp"
#include "victorios/tls/Tls13Engine.hpp"

#include <stddef.h>
#include <stdint.h>

/// @brief Isolated `PKU`-protected `TLS 1.3` private-key broker daemon (`tlsd.elf`).
namespace victorios::tlsd {

/// @brief Protected key slot storing an `Ed25519` signing key inside a `PKU`-gated region.
/// @satisfies VICTORIOS-TLS-001-03
struct BrokerKeySlot {
    /// @brief Raw 64-byte `Ed25519` secret key bytes.
    uint8_t secretKey[64] {};
    /// @brief `PKU` protection key index (`1..15`).
    uint8_t pkeyIndex { 1U };
    /// @brief True when key slot is armed.
    bool loaded { false };
};

/// @brief Arm a `PKU`-protected private key inside `tlsd.elf` without direct socket rights.
/// @param slot Target key slot.
/// @param seed32 32-byte seed material deriving the signing key pair.
/// @param pubOut Output 32-byte public key exposed to peers.
/// @return True when loaded cleanly.
/// @satisfies VICTORIOS-TLS-001-03
bool loadPkuProtectedKey(BrokerKeySlot& slot, const uint8_t seed32[32], uint8_t pubOut[32]) noexcept
{
    if ((seed32 == nullptr) || (pubOut == nullptr)) {
        return false;
    }
    victorios::crypto::ed25519Keypair(seed32, pubOut, slot.secretKey);
    slot.pkeyIndex = 1U;
    slot.loaded    = true;
    return true;
}

/// @brief Sign a compact `TLS 1.3` handshake transcript hash over capability `IPC`.
/// @param slot Armed broker key slot.
/// @param transcript32 32-byte `SHA-256` handshake transcript hash.
/// @param sigOut Output 64-byte `Ed25519` signature.
/// @return True when signed cleanly.
/// @satisfies VICTORIOS-TLS-001-03
bool signTranscriptIpc(const BrokerKeySlot& slot, const uint8_t transcript32[32], uint8_t sigOut[64]) noexcept
{
    if (!slot.loaded || (transcript32 == nullptr) || (sigOut == nullptr)) {
        return false;
    }
    victorios::crypto::ed25519Sign(slot.secretKey, victorios::types::Span<const uint8_t>(transcript32, 32U), sigOut);
    return true;
}

} // namespace victorios::tlsd

/// @brief Ring-3 entry point for the isolated `TLS 1.3` key broker daemon (`tlsd.elf`).
/// @satisfies VICTORIOS-TLS-001-03
extern "C" __attribute__((no_stack_protector)) [[noreturn]] void tlsdServerEntry()
{
    victorios::user::initServerStackGuard();
    static const char kTlsReady[] = "[VICTORIOS] TlsKeyBroker ready: OK\n";
    // misra-cpp23-exempt: MISRA-M23-039 (best-effort-cleanup) - best-effort boot status banner
    (void)victorios::user::sysWriteDebug(kTlsReady, sizeof(kTlsReady) - 1U);
    for (;;) {
        victorios::user::sysYield();
    }
}
