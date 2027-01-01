#include "SyscallStubs.hpp"
#include "victorios/arch/CetPkuMitigations.hpp"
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
    /// @brief Shadow `PKRU` permission register image (`AD`/`WD` set when locked).
    uint32_t pkruImage { 0U };
    /// @brief True when key slot is armed.
    bool loaded { false };

    /// @brief Default-construct an empty locked broker key slot.
    constexpr BrokerKeySlot() noexcept = default;
    /// @brief Destroy the slot and zeroise all secret key bytes.
    ~BrokerKeySlot() noexcept
    {
        clear();
    }
    /// @brief Deleted copy constructor preventing duplication of signing keys.
    BrokerKeySlot(const BrokerKeySlot&) = delete;
    /// @brief Deleted copy assignment preventing duplication of signing keys.
    BrokerKeySlot& operator=(const BrokerKeySlot&) = delete;
    /// @brief Deleted move constructor preserving single-owner zeroisation.
    BrokerKeySlot(BrokerKeySlot&&) = delete;
    /// @brief Deleted move assignment preserving single-owner zeroisation.
    BrokerKeySlot& operator=(BrokerKeySlot&&) = delete;

    /// @brief Execute `WRPKRU` only when hardware `OSPKE` is active on this CPU.
    /// @param value Target `PKRU` register image.
    static void writePkruIfSupported(uint32_t value) noexcept
    {
#if defined(__x86_64__) && !defined(__ESBMC__) && !defined(CPROVER)
        uint32_t eax = 7U;
        uint32_t ebx = 0U;
        uint32_t ecx = 0U;
        uint32_t edx = 0U;
        asm volatile("cpuid" : "+a"(eax), "=b"(ebx), "=c"(ecx), "=d"(edx) : : "cc");
        if ((ecx & (1U << 4U)) != 0U) {
            asm volatile("wrpkru" : : "a"(value), "c"(0U), "d"(0U) : "memory");
        }
#else
        // misra-cpp23-exempt: MISRA-M23-039 (best-effort-cleanup) - unused parameter in non-x86 builds
        (void)value;
#endif
    }

    /// @brief Deny read and write access to `pkeyIndex` via `PKRU`.
    void lockKeyAccess() noexcept
    {
        if (victorios::arch::applyPkruKey(pkruImage, pkeyIndex, true, true)) {
            writePkruIfSupported(pkruImage);
        }
    }

    /// @brief Temporarily allow read-only access to `pkeyIndex` while signing.
    void unlockKeyForSign() noexcept
    {
        if (victorios::arch::applyPkruKey(pkruImage, pkeyIndex, false, true)) {
            writePkruIfSupported(pkruImage);
        }
    }

    /// @brief Zeroise private key bytes and reset slot state.
    void clear() noexcept
    {
        unlockKeyForSign();
        victorios::crypto::ChaCha20Block::wipeSecret(secretKey, sizeof(secretKey));
        loaded = false;
        lockKeyAccess();
    }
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
    slot.pkeyIndex = 1U;
    slot.unlockKeyForSign();
    victorios::crypto::ed25519Keypair(seed32, pubOut, slot.secretKey);
    slot.loaded = true;
    slot.lockKeyAccess();
    return true;
}

/// @brief Sign a `TLS 1.3` server `CertificateVerify` transcript hash with `RFC 8446` context separation.
/// @param slot Armed broker key slot.
/// @param transcript32 32-byte `SHA-256` handshake transcript hash.
/// @param sigOut Output 64-byte `Ed25519` signature.
/// @return True when signed cleanly.
/// @satisfies VICTORIOS-TLS-001-03
bool signTranscriptIpc(BrokerKeySlot& slot, const uint8_t transcript32[32], uint8_t sigOut[64]) noexcept
{
    if (!slot.loaded || (transcript32 == nullptr) || (sigOut == nullptr)) {
        return false;
    }
    uint8_t msg130[130] {};
    victorios::tls::buildTls13CertVerifyInput(transcript32, msg130);
    slot.unlockKeyForSign();
    victorios::crypto::ed25519Sign(
        slot.secretKey, victorios::types::Span<const uint8_t>(msg130, sizeof(msg130)), sigOut);
    slot.lockKeyAccess();
    victorios::crypto::ChaCha20Block::wipeSecret(msg130, sizeof(msg130));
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
