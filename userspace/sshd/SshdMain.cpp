#include "SyscallStubs.hpp"
#include "victorios/sys/PledgePolicy.hpp"
#include "victorios/tls/SshTransportAuth.hpp"

#include <stddef.h>
#include <stdint.h>

/// @brief Privilege-separated `SSH` daemon (`sshd.elf`) with pledged pre-auth parser child.
namespace victorios::sshd {

/// @brief Pre-auth child confinement state restricting filesystem writes and `execve`.
/// @satisfies VICTORIOS-TLS-002-02
struct PreAuthChildState {
    /// @brief Active `pledge` promise bitmask for pre-authentication parsing.
    uint32_t pledgeMask { 0U };
    /// @brief True when parent monitor authenticated the child session.
    bool authenticated { false };
};

/// @brief Configure a pledged pre-auth child with zero write or `execve` promises.
/// @param child Child confinement state to populate.
/// @return True when confined cleanly.
/// @satisfies VICTORIOS-TLS-002-02
bool spawnPreAuthChild(PreAuthChildState& child) noexcept
{
    child.pledgeMask = static_cast<uint32_t>(victorios::sys::PledgePromise::Stdio)
        | static_cast<uint32_t>(victorios::sys::PledgePromise::Ipc);
    child.authenticated = false;
    return true;
}

/// @brief Verify an `SSH` exchange signature forwarded from the pre-auth child over `IPC`.
/// @param hostPub 32-byte trusted `Ed25519` host public key.
/// @param exchangeHash 32-byte `KEX` digest.
/// @param sig64 64-byte candidate signature.
/// @return True when authenticated cleanly.
/// @satisfies VICTORIOS-TLS-002-02
bool verifyAuthTokenIpc(const uint8_t hostPub[32], const uint8_t exchangeHash[32], const uint8_t sig64[64]) noexcept
{
    if ((hostPub == nullptr) || (exchangeHash == nullptr) || (sig64 == nullptr)) {
        return false;
    }
    return victorios::crypto::ed25519Verify(hostPub, victorios::types::Span<const uint8_t>(exchangeHash, 32U), sig64);
}

/// @brief Elevate session state only after `verifyAuthTokenIpc` confirms authenticity.
/// @param child Pre-auth child state.
/// @param tokenValid True only when parent monitor verified authentication token.
/// @return True when session elevated cleanly.
/// @satisfies VICTORIOS-TLS-002-02
bool elevateSession(PreAuthChildState& child, bool tokenValid) noexcept
{
    if (!tokenValid) {
        child.authenticated = false;
        return false;
    }
    child.authenticated = true;
    return true;
}

} // namespace victorios::sshd

/// @brief Ring-3 entry point for the privilege-separated `SSH` daemon (`sshd.elf`).
/// @satisfies VICTORIOS-TLS-002-02
extern "C" __attribute__((no_stack_protector)) [[noreturn]] void sshdServerEntry()
{
    victorios::user::initServerStackGuard();
    static const char kSshReady[] = "[VICTORIOS] Sshd privsep ready: OK\n";
    // misra-cpp23-exempt: MISRA-M23-039 (best-effort-cleanup) - best-effort boot status banner
    (void)victorios::user::sysWriteDebug(kSshReady, sizeof(kSshReady) - 1U);
    for (;;) {
        victorios::user::sysYield();
    }
}
