#ifndef _DEFAULT_SOURCE
#define _DEFAULT_SOURCE 1
#endif
#include "../ipc/IpcClient.hpp"
#include "victorios/abi/Syscall.hpp"
#include "victorios/fs/MountProviderOps.hpp"

#include <errno.h>
#include <stddef.h>
#include <stdint.h>
#include <sys/mount.h>

static_assert(sizeof(struct MountProviderReq) == sizeof(victorios::fs::MountWireReq),
    "MountProviderReq must match MountWireReq layout");
static_assert(sizeof(struct MountProviderRep) == sizeof(victorios::fs::MountWireRep),
    "MountProviderRep must match MountWireRep layout");
static_assert(MOUNT_TRANSFER_WINDOW_BYTES == victorios::fs::kMountTransferBytes,
    "MOUNT_TRANSFER_WINDOW_BYTES must match kMountTransferBytes");

/// @brief Register a root-owned external `VFS` mount provider and map its `64 kB` transfer window.
/// @param target Normalised absolute mount path (excluding `/`, `/dev`, and `/proc`).
/// @param flags Bitwise combination of `MNT_RDONLY` and `MNT_CLOEXEC`.
/// @param out_window Optional output receiving the mapped `64 kB` shared transfer window.
/// @param out_window_bytes Optional output receiving the transfer window size in bytes.
/// @return Pollable provider file descriptor on success, or `-1` with `errno` set.
/// @satisfies VICTORIOS-CORE-004-05
extern "C" int mount_provider(const char* target, uint32_t flags, void** out_window, size_t* out_window_bytes)
{
    if ((target == nullptr) || (target[0] != '/')) {
        errno = EINVAL;
        return -1;
    }
    victorios::libc::detail::IpcLockGuard lock;
    auto& client         = victorios::libc::detail::ipcClient();
    auto& transport      = victorios::libc::detail::syscallTransport();
    const size_t pathLen = client.copyPath(target);
    if (pathLen == 0U) {
        errno = EINVAL;
        return -1;
    }
    victorios::ipc::IpcMessage rep {};
    const int64_t fd = client.posixCall(victorios::ipc::PosixOp::MountProvider, static_cast<uint64_t>(pathLen),
        static_cast<uint64_t>(flags), 0ULL, rep);
    if (fd < 0LL) {
        errno = victorios::libc::toErrno(fd);
        return -1;
    }
    if (rep.transferCapSlot == victorios::ipc::kInvalidCapSlot) {
        int unusedErr = 0;
        (void)client.closeFd(static_cast<int>(fd), unusedErr);
        errno = ENOMEM;
        return -1;
    }
    constexpr uint64_t kCapSlot = 3ULL;
    const uint64_t bytes = rep.regs[2] != 0ULL ? rep.regs[2] : static_cast<uint64_t>(MOUNT_TRANSFER_WINDOW_BYTES);
    const int64_t mapped = transport.syscall4(
        static_cast<uint64_t>(victorios::abi::SyscallNumber::VmMapShared), 0ULL, kCapSlot, bytes, 3ULL);
    (void)transport.syscall3(static_cast<uint64_t>(victorios::abi::SyscallNumber::CapRevoke), kCapSlot, 0ULL, 0ULL);
    if (mapped <= 0LL) {
        int unusedErr = 0;
        (void)client.closeFd(static_cast<int>(fd), unusedErr);
        errno = mapped < 0LL ? victorios::libc::toErrno(mapped) : ENOMEM;
        return -1;
    }
    const uint64_t mappedAddr = static_cast<uint64_t>(mapped);
    if (out_window != nullptr) {
        victorios::libc::detail::noteLibcMapping(mappedAddr, bytes);
        *out_window = __builtin_bit_cast(void*, static_cast<uintptr_t>(mappedAddr));
    } else {
        (void)transport.syscall3(
            static_cast<uint64_t>(victorios::abi::SyscallNumber::VmUnmap), mappedAddr, bytes, 0ULL);
    }
    if (out_window_bytes != nullptr)
        *out_window_bytes = static_cast<size_t>(bytes);
    return static_cast<int>(fd);
}

/// @brief Unmount an active external `VFS` mount provider at `target`.
/// @param target Normalised absolute mount path.
/// @param flags Optional unmount flags (`MNT_FORCE`, `MNT_DETACH`).
/// @return Zero on success, or `-1` with `errno` set.
/// @satisfies VICTORIOS-CORE-004-05
extern "C" int umount2(const char* target, int flags)
{
    if ((target == nullptr) || (target[0] != '/')) {
        errno = EINVAL;
        return -1;
    }
    victorios::libc::detail::IpcLockGuard lock;
    auto& client         = victorios::libc::detail::ipcClient();
    const size_t pathLen = client.copyPath(target);
    if (pathLen == 0U) {
        errno = EINVAL;
        return -1;
    }
    victorios::ipc::IpcMessage rep {};
    const int64_t rc = client.posixCall(
        victorios::ipc::PosixOp::Umount, static_cast<uint64_t>(pathLen), static_cast<uint64_t>(flags), 0ULL, rep);
    if (rc < 0LL) {
        errno = victorios::libc::toErrno(rc);
        return -1;
    }
    return 0;
}
