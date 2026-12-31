#include "KernelDeclarations.hpp"
#include "victorios/elf/MerkleVerity.hpp"
#include "victorios/sys/SecurityPosture.hpp"

namespace victorios::kernel {

/// @brief Enforce mandatory signed-execution checks on `execve` under hardened postures.
/// @param cur Active thread executing the new image.
/// @param isSignedVerified True when the target image passed dual-signature verification.
/// @return Zero when execution is allowed, or `kErrPerm` under hardened postures.
/// @satisfies VICTORIOS-ELF-003-02
int64_t enforceSecureExec(const victorios::sched::ThreadControlBlock* cur, bool isSignedVerified) noexcept
{
    if (cur == nullptr) {
        return victorios::abi::kErrBadCap;
    }
    const victorios::sys::PosturePolicy policy = victorios::sys::SecurityPostureParser::compileTimePolicy();
    if (policy.requireSignedExec && !isSignedVerified && !cur->execVerified) {
        return victorios::abi::kErrPerm;
    }
    return 0LL;
}

/// @brief Validate anonymous `PROT_EXEC` mappings against hardened execution posture policy.
/// @param writable True when the requested mapping allows writes (`PROT_WRITE`).
/// @param executable True when the requested mapping allows execution (`PROT_EXEC`).
/// @param isSharedMemory True when the mapping backs writable shared memory.
/// @return Zero when permitted, or `kErrPermission` when denied by posture.
/// @satisfies VICTORIOS-ELF-003-02
int64_t verifyProtExecMapping(bool writable, bool executable, bool isSharedMemory) noexcept
{
    if (!executable) {
        return 0LL;
    }
    const victorios::sys::PosturePolicy policy = victorios::sys::SecurityPostureParser::compileTimePolicy();
    if (!victorios::elf::checkNoExecMountPolicy(policy.requireSignedExec, writable, false, isSharedMemory)) {
        return victorios::abi::kErrPermission;
    }
    return 0LL;
}

/// @brief Reject execution attempts targeting writable or `noexec`-flagged mounts.
/// @param isWritableMount True when the backing mount is mounted read-write.
/// @param isNoExecMount True when the backing mount carries `noexec`.
/// @return Zero when permitted, or `kErrPerm` when rejected.
/// @satisfies VICTORIOS-ELF-003-02
int64_t rejectWritableMountExec(bool isWritableMount, bool isNoExecMount) noexcept
{
    const victorios::sys::PosturePolicy policy = victorios::sys::SecurityPostureParser::compileTimePolicy();
    if (!victorios::elf::checkNoExecMountPolicy(policy.requireSignedExec, isWritableMount, isNoExecMount, false)) {
        return victorios::abi::kErrPerm;
    }
    return 0LL;
}

} // namespace victorios::kernel
