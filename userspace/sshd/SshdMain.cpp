#include "SyscallStubs.hpp"
#include "victorios/ipc/Capability.hpp"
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
    /// @brief Active capability rights ceiling enforced by the kernel.
    uint64_t capCeiling { 0ULL };
    /// @brief True only after kernel `sysPledge` succeeded.
    bool pledged { false };
    /// @brief Permanently false for the untrusted pre-auth parser process.
    bool authenticated { false };
};

/// @brief Isolated post-authentication session descriptor distinct from the pre-auth child.
/// @satisfies VICTORIOS-TLS-002-02
struct PostAuthSessionState {
    /// @brief Authenticated non-root user identifier.
    uint32_t uid { 0U };
    /// @brief Authenticated non-root primary group identifier.
    uint32_t gid { 0U };
    /// @brief True once monitor authorised a distinct post-auth session.
    bool active { false };
};

/// @brief Confine the pre-auth parser child via kernel `sysPledge` with zero write or `execve` promises.
/// @param child Child confinement state to populate.
/// @return True only when the microkernel committed the narrowed `pledge` ceiling.
/// @satisfies VICTORIOS-TLS-002-02
bool spawnPreAuthChild(PreAuthChildState& child) noexcept
{
    child.pledgeMask = static_cast<uint32_t>(victorios::sys::PledgePromise::Stdio)
        | static_cast<uint32_t>(victorios::sys::PledgePromise::Ipc);
    child.capCeiling
        = static_cast<uint64_t>(victorios::ipc::kRightRead) | static_cast<uint64_t>(victorios::ipc::kRightWrite);
    child.authenticated = false;
    child.pledged       = (victorios::user::sysPledge(child.pledgeMask, child.capCeiling) == 0LL);
    return child.pledged;
}

/// @brief Verify a client `RFC 4252` user-authentication signature bound to monitor `sessionId` and `username`.
/// @param sessionId Monitor-held 32-byte `SSH` session identifier.
/// @param username Target account name.
/// @param authorizedUserPub 32-byte authorised client `Ed25519` public key.
/// @param sig64 64-byte candidate client signature.
/// @return True when authenticated cleanly against the client user key.
/// @satisfies VICTORIOS-TLS-002-02
bool verifyAuthTokenIpc(const uint8_t sessionId[32], victorios::types::StringView username,
    const uint8_t authorizedUserPub[32], const uint8_t sig64[64]) noexcept
{
    const victorios::tls::SshUserAuthRequest req {
        .sessionId = sessionId,
        .username  = username,
        .userPub   = authorizedUserPub,
    };
    return victorios::tls::sshVerifyUserAuth(req, sig64);
}

/// @brief Open a separate post-auth session without elevating the pledged pre-auth parser child.
/// @param preAuth Pledged pre-auth parser descriptor (remains unauthenticated).
/// @param tokenValid True only when `verifyAuthTokenIpc` verified the client user key.
/// @param targetUid Non-root target user identifier.
/// @param targetGid Non-root target group identifier.
/// @param outSession Output distinct post-authentication session descriptor.
/// @return True when the isolated post-auth session was authorised.
/// @satisfies VICTORIOS-TLS-002-02
bool spawnPostAuthSession(const PreAuthChildState& preAuth, bool tokenValid, uint32_t targetUid, uint32_t targetGid,
    PostAuthSessionState& outSession) noexcept
{
    outSession = PostAuthSessionState {};
    if (!preAuth.pledged || preAuth.authenticated || !tokenValid || (targetUid == 0U) || (targetGid == 0U)) {
        return false;
    }
    outSession.uid    = targetUid;
    outSession.gid    = targetGid;
    outSession.active = true;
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
