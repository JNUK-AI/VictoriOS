#include "SyscallStubs.hpp"
#include "victorios/abi/Syscall.hpp"
#include "victorios/ipc/ServiceProtocol.hpp"
#include "victorios/net/SocketCapPolicy.hpp"
#include "victorios/sys/ManifestConfine.hpp"
#include "victorios/sys/ProcessTable.hpp"

#include <stddef.h>
#include <stdint.h>

namespace victorios::posix {

namespace {

/// @brief Stored per-process confinement state applied by `applyManifestOnSpawn`.
/// @satisfies VICTORIOS-MAC-003-03
struct ProcessSandboxSlot {
    /// @brief Owning POSIX process identifier (`0` means unused slot).
    int32_t pid { 0 };
    /// @brief True when this slot holds active manifest confinement state.
    bool active { false };
    /// @brief Compiled pledge and capability-rights bundle.
    victorios::sys::ConfinementBundle bundle {};
    /// @brief Attenuated socket capability table enforced by `posix.elf`.
    victorios::net::SocketCapTable sockets {};
};

/// @brief Return the bounded singleton per-process sandbox table owned by `posix.elf`.
/// @return Pointer to static sandbox slot array.
/// @satisfies VICTORIOS-MAC-003-03
ProcessSandboxSlot* sandboxSlots() noexcept
{
    static ProcessSandboxSlot slots[victorios::sys::kMaxProcesses] {};
    return slots;
}

/// @brief Locate or claim a sandbox slot for `pid`.
/// @param pid Target POSIX process identifier.
/// @param create True to claim an empty slot when absent.
/// @return Matching slot pointer, or `nullptr` when absent or full.
/// @satisfies VICTORIOS-MAC-003-03
ProcessSandboxSlot* findSandboxSlot(int32_t pid, bool create) noexcept
{
    if (pid <= 0) {
        return nullptr;
    }
    ProcessSandboxSlot* const slots = sandboxSlots();
    ProcessSandboxSlot* freeSlot    = nullptr;
    for (size_t i = 0U; i < victorios::sys::kMaxProcesses; ++i) {
        if (slots[i].active && (slots[i].pid == pid)) {
            return &slots[i];
        }
        if ((freeSlot == nullptr) && !slots[i].active) {
            freeSlot = &slots[i];
        }
    }
    if (create && (freeSlot != nullptr)) {
        freeSlot->pid    = pid;
        freeSlot->active = true;
        return freeSlot;
    }
    return nullptr;
}

} // namespace

/// @brief Translate manifest socket rules into a locked `SocketCapTable` for a spawned child.
/// @param manifest Parsed application manifest.
/// @param lockTable True to lock the table immediately before user `main`.
/// @param outTable Destination socket capability table.
/// @return True when all rules compiled cleanly.
/// @satisfies VICTORIOS-MAC-003-03
bool pushChildSocketCaps(
    const victorios::sys::AppManifest& manifest, bool lockTable, victorios::net::SocketCapTable& outTable) noexcept
{
    outTable = victorios::net::SocketCapTable {};
    for (size_t i = 0U; i < manifest.socketCount; ++i) {
        const victorios::sys::ManifestSocketRule& src = manifest.sockets[i];
        victorios::net::SocketCapRule dst {};
        dst.protocol     = src.protocol;
        dst.direction    = static_cast<victorios::net::SocketDir>(src.direction);
        dst.port         = src.port;
        dst.loopbackOnly = src.loopbackOnly;
        if (!victorios::net::addSocketCapRule(outTable, dst)) {
            return false;
        }
    }
    if (lockTable) {
        victorios::net::lockSocketCapTable(outTable);
    }
    return true;
}

/// @brief Compile and lock `pledge`, `unveil`, and socket ceilings for a spawned child process.
/// @param manifest Parsed application manifest.
/// @param posture Active deployment posture policy.
/// @param outBundle Output compiled confinement bundle.
/// @param outSockets Output socket capability table.
/// @return True when confinement locked cleanly.
/// @satisfies VICTORIOS-MAC-003-03
bool lockChildPledgeAndUnveil(const victorios::sys::AppManifest& manifest, const victorios::sys::PosturePolicy& posture,
    victorios::sys::ConfinementBundle& outBundle, victorios::net::SocketCapTable& outSockets) noexcept
{
    if (!victorios::sys::compileManifestConfinement(manifest, posture, outBundle)) {
        return false;
    }
    return pushChildSocketCaps(manifest, outBundle.lockOnStart, outSockets);
}

/// @brief Apply manifest confinement ceilings on `posix_spawn` and persist them for `childPid`.
/// @param manifest Parsed application manifest.
/// @param parentBundle Enclosing parent confinement bundle (nullable for init).
/// @param childPid Optional POSIX PID receiving persisted confinement state.
/// @return Zero on success, or `kErrPerm` on escalation attempt.
/// @satisfies VICTORIOS-MAC-003-03
int64_t applyManifestOnSpawn(const victorios::sys::AppManifest& manifest,
    const victorios::sys::ConfinementBundle* parentBundle, int32_t childPid) noexcept
{
    const victorios::sys::PosturePolicy posture = victorios::sys::SecurityPostureParser::compileTimePolicy();
    victorios::sys::ConfinementBundle childBundle {};
    victorios::net::SocketCapTable childSockets {};
    if (!lockChildPledgeAndUnveil(manifest, posture, childBundle, childSockets)) {
        return victorios::abi::kErrInvalidArg;
    }
    if ((parentBundle != nullptr) && !victorios::sys::verifyConfinementAttenuates(*parentBundle, childBundle)) {
        return victorios::abi::kErrPerm;
    }
    if (childPid > 0) {
        ProcessSandboxSlot* slot = findSandboxSlot(childPid, true);
        if (slot == nullptr) {
            return victorios::abi::kErrNoMem;
        }
        slot->bundle  = childBundle;
        slot->sockets = childSockets;
    }
    return 0LL;
}

/// @brief Clone parent manifest confinement state onto a forked child PID.
/// @param parentPid Parent process identifier.
/// @param childPid Child process identifier.
/// @return True when parent had active confinement state (requiring VFS unveil cloning).
/// @satisfies VICTORIOS-MAC-003-03
bool cloneProcessSandbox(int32_t parentPid, int32_t childPid) noexcept
{
    const ProcessSandboxSlot* parent = findSandboxSlot(parentPid, false);
    if (parent == nullptr) {
        return false;
    }
    ProcessSandboxSlot* child = findSandboxSlot(childPid, true);
    if (child != nullptr) {
        child->bundle  = parent->bundle;
        child->sockets = parent->sockets;
    }
    return true;
}

/// @brief Clone parent sandbox and notify `vfs.elf` when active confinement exists.
/// @param vfsEp Active `vfs.elf` endpoint capability slot.
/// @param parentPid Parent process identifier.
/// @param childPid Child process identifier.
/// @satisfies VICTORIOS-MAC-003-03
void cloneSandboxWithVfs(uint32_t vfsEp, int32_t parentPid, int32_t childPid) noexcept
{
    if (!cloneProcessSandbox(parentPid, childPid)) {
        return;
    }
    victorios::ipc::IpcMessage uReq {};
    victorios::ipc::IpcMessage uRep {};
    uReq.label   = static_cast<uint64_t>(victorios::ipc::VfsOp::Unveil);
    uReq.regs[0] = static_cast<uint64_t>(parentPid);
    uReq.regs[1] = static_cast<uint64_t>(childPid);
    uReq.regs[2] = 1ULL;
    // misra-cpp23-exempt: MISRA-M23-039 (best-effort-cleanup) - best-effort unveil clone on fork
    (void)victorios::user::sysIpcCallFast(vfsEp, &uReq, &uRep);
}

/// @brief Clear persisted manifest confinement state for a terminated process.
/// @param pid Terminated process identifier.
/// @return True when active confinement state existed and was removed.
/// @satisfies VICTORIOS-MAC-003-03
bool clearProcessSandbox(int32_t pid) noexcept
{
    ProcessSandboxSlot* slot = findSandboxSlot(pid, false);
    if (slot == nullptr) {
        return false;
    }
    *slot = ProcessSandboxSlot {};
    return true;
}

/// @brief Enforce a process's locked `SocketCapTable` on socket creation, bind, or connect.
/// @param pid Calling process identifier.
/// @param opKind Operation (`0=create`, `1=bind`, `2=connect`).
/// @param protocol Transport protocol (`1=tcp`, `2=udp`).
/// @param ipv4Host Target IPv4 address in host byte order.
/// @param port Target port number.
/// @return Zero when permitted, or `kErrPermission` when denied by locked rules.
/// @satisfies VICTORIOS-MAC-003-03
int64_t checkProcessSocketOp(int32_t pid, uint8_t opKind, uint8_t protocol, uint32_t ipv4Host, uint16_t port) noexcept
{
    const ProcessSandboxSlot* slot = findSandboxSlot(pid, false);
    if ((slot == nullptr) || !slot->sockets.locked) {
        return 0LL;
    }
    bool ok = false;
    if (opKind == 0U) {
        ok = victorios::net::allowSocketCreate(slot->sockets, protocol);
    } else if (opKind == 1U) {
        ok = victorios::net::allowSocketBind(slot->sockets, protocol, ipv4Host, port);
    } else {
        ok = victorios::net::allowSocketConnect(slot->sockets, protocol, ipv4Host, port);
    }
    return ok ? 0LL : victorios::abi::kErrPermission;
}

} // namespace victorios::posix
