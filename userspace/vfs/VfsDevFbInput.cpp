#include "SyscallStubs.hpp"
#include "victorios/abi/Syscall.hpp"
#include "victorios/ipc/ServiceProtocol.hpp"

#include <stddef.h>
#include <stdint.h>

/// @brief Capability slot inside `vfs.elf` receiving relayed framebuffer capabilities from `drv.elf`.
inline constexpr uint32_t kVfsFbRelayCapSlot = 20U;

/// @brief Driver endpoint capability slot inside `vfs.elf`.
inline constexpr uint32_t kVfsDrvEpSlot = 2U;

/// @brief Copy a bounded byte slice between Ring-3 shared IPC buffers.
/// @param dst Destination byte buffer.
/// @param src Source byte buffer.
/// @param len Number of bytes to copy.
/// @satisfies VICTORIOS-CORE-003-06
static void copyBufBytes(uint8_t* dst, const uint8_t* src, size_t len) noexcept
{
    if (len > 0U)
        __builtin_memcpy(dst, src, len);
}

/// @brief Invoke `drv.elf` fast `IPC` and retry once on `kErrPipe` during Active-Standby failover.
/// @param req Outgoing driver request message.
/// @param rep Output driver reply message.
/// @return Zero on success, or negative kernel errno.
/// @satisfies VICTORIOS-CORE-003-06
int64_t callDriverIpcWithFailoverRetry(const victorios::ipc::IpcMessage& req, victorios::ipc::IpcMessage& rep) noexcept
{
    const int64_t rc = victorios::user::sysIpcCallFast(kVfsDrvEpSlot, &req, &rep);
    if (rc == victorios::abi::kErrPipe)
        return victorios::user::sysIpcCallFast(kVfsDrvEpSlot, &req, &rep);
    return rc;
}

/// @brief Forward `/dev/fb0` operations (`FbGetInfo..FbRelease`) from `posix.elf` to `drv.elf`.
/// @param op Incoming `VfsOp` opcode.
/// @param req Incoming `IPC` request message.
/// @param rep Outgoing `IPC` reply message.
/// @param posixBuf Shared `IPC` buffer between `posix.elf` and `vfs.elf`.
/// @param drvBuf Shared `IPC` buffer between `vfs.elf` and `drv.elf`.
/// @return True when `op` was a framebuffer request handled by this unit.
/// @satisfies VICTORIOS-CORE-003-06
bool forwardFbOpToDriver(victorios::ipc::VfsOp op, const victorios::ipc::IpcMessage& req,
    victorios::ipc::IpcMessage& rep, victorios::ipc::SharedIpcBuffer* posixBuf,
    victorios::ipc::SharedIpcBuffer* drvBuf) noexcept
{
    victorios::ipc::IpcMessage dReq {};
    victorios::ipc::IpcMessage dRep {};
    switch (op) {
    case victorios::ipc::VfsOp::FbGetInfo:
        dReq.label = static_cast<uint64_t>(victorios::ipc::DriverOp::FbGetInfo);
        break;
    case victorios::ipc::VfsOp::FbSetMode:
        dReq.label   = static_cast<uint64_t>(victorios::ipc::DriverOp::FbSetMode);
        dReq.regs[0] = req.regs[0];
        break;
    case victorios::ipc::VfsOp::FbGetMapCap:
        dReq.label   = static_cast<uint64_t>(victorios::ipc::DriverOp::FbGetMapCap);
        dReq.regs[0] = req.regs[0];
        dReq.regs[1] = kVfsFbRelayCapSlot;
        // misra-cpp23-exempt: MISRA-M23-039 (best-effort-cleanup) - best-effort resource rollback on cleanup path
        (void)victorios::user::sysCapRevoke(kVfsFbRelayCapSlot);
        break;
    case victorios::ipc::VfsOp::FbRelease:
        dReq.label = static_cast<uint64_t>(victorios::ipc::DriverOp::FbRelease);
        break;
    default:
        return false;
    }
    const int64_t rc = (op == victorios::ipc::VfsOp::FbGetMapCap)
        ? victorios::user::sysIpcCall(kVfsDrvEpSlot, &dReq, &dRep)
        : callDriverIpcWithFailoverRetry(dReq, dRep);
    if (rc != 0LL) {
        rep.regs[0] = static_cast<uint64_t>(victorios::abi::kErrIo);
        return true;
    }
    if ((op == victorios::ipc::VfsOp::FbGetInfo) && (static_cast<int64_t>(dRep.regs[0]) == 0LL))
        copyBufBytes(posixBuf->data, drvBuf->data, 32U);
    rep.regs[0] = dRep.regs[0];
    rep.regs[1] = dRep.regs[1];
    rep.regs[2] = dRep.regs[2];
    if ((op == victorios::ipc::VfsOp::FbGetMapCap) && (static_cast<int64_t>(dRep.regs[0]) == 0LL)
        && (dRep.transferCapSlot != victorios::ipc::kInvalidCapSlot)) {
        rep.transferCapSlot = kVfsFbRelayCapSlot;
        rep.recvCapSlot     = static_cast<uint32_t>(req.regs[1]);
    }
    return true;
}

/// @brief Copy reply payload bytes from `drv.elf` into the caller `posix.elf` shared buffer.
/// @param op Incoming `VfsOp` opcode.
/// @param subOp Optional sub-operation register (`req.regs[0]`).
/// @param drvRc Signed status returned by `drv.elf`.
/// @param posixBuf Shared `IPC` buffer between `posix.elf` and `vfs.elf`.
/// @param drvBuf Shared `IPC` buffer between `vfs.elf` and `drv.elf`.
/// @satisfies VICTORIOS-SRV-VFS-001-27
static void copyPlatformReplyPayload(victorios::ipc::VfsOp op, uint64_t subOp, int64_t drvRc,
    victorios::ipc::SharedIpcBuffer* posixBuf, const victorios::ipc::SharedIpcBuffer* drvBuf) noexcept
{
    if ((op == victorios::ipc::VfsOp::RasGetReport) && (drvRc == 0LL))
        copyBufBytes(posixBuf->data, drvBuf->data, sizeof(victorios::ipc::PlatformRasSnapshot));
    else if ((op == victorios::ipc::VfsOp::AudioIo) && (subOp == 0ULL) && (drvRc == 0LL))
        copyBufBytes(posixBuf->data, drvBuf->data, sizeof(victorios::ipc::PlatformAudioInfo));
    else if (op == victorios::ipc::VfsOp::GpuCtl)
        copyBufBytes(posixBuf->data, drvBuf->data, sizeof(victorios::ipc::PlatformGpuReply));
    else {
        // No reply payload required for PCM write acknowledgements.
    }
}

/// @brief Forward platform `RAS`, `HDA` audio, and `GPU` control operations to `drv.elf`.
/// @param op Incoming `VfsOp` opcode.
/// @param req Incoming `IPC` request message.
/// @param rep Outgoing `IPC` reply message.
/// @param posixBuf Shared `IPC` buffer between `posix.elf` and `vfs.elf`.
/// @param drvBuf Shared `IPC` buffer between `vfs.elf` and `drv.elf`.
/// @return True when `op` matched a platform device operation.
/// @satisfies VICTORIOS-SRV-VFS-001-27
static bool forwardPlatformOpToDriver(victorios::ipc::VfsOp op, const victorios::ipc::IpcMessage& req,
    victorios::ipc::IpcMessage& rep, victorios::ipc::SharedIpcBuffer* posixBuf,
    victorios::ipc::SharedIpcBuffer* drvBuf) noexcept
{
    victorios::ipc::IpcMessage dReq {};
    victorios::ipc::IpcMessage dRep {};
    if (op == victorios::ipc::VfsOp::RasGetReport) {
        dReq.label = static_cast<uint64_t>(victorios::ipc::DriverOp::RasGetReport);
    } else if (op == victorios::ipc::VfsOp::AudioIo) {
        dReq.label   = static_cast<uint64_t>(victorios::ipc::DriverOp::AudioIo);
        dReq.regs[0] = req.regs[0];
        dReq.regs[1] = req.regs[1];
        if (req.regs[0] == 1ULL)
            copyBufBytes(
                drvBuf->data, posixBuf->data, req.regs[1] < 4096ULL ? static_cast<size_t>(req.regs[1]) : 4096U);
    } else if (op == victorios::ipc::VfsOp::GpuCtl) {
        dReq.label = static_cast<uint64_t>(victorios::ipc::DriverOp::GpuCtl);
        copyBufBytes(drvBuf->data, posixBuf->data, sizeof(victorios::ipc::PlatformGpuRequest));
    } else {
        return false;
    }
    if (callDriverIpcWithFailoverRetry(dReq, dRep) != 0LL) {
        rep.regs[0] = static_cast<uint64_t>(victorios::abi::kErrIo);
        return true;
    }
    copyPlatformReplyPayload(op, req.regs[0], static_cast<int64_t>(dRep.regs[0]), posixBuf, drvBuf);
    rep.regs[0] = dRep.regs[0];
    return true;
}

/// @brief Forward `/dev/input0` and platform `RAS`/audio/`GPU` operations from `posix.elf` to `drv.elf`.
/// @param op Incoming `VfsOp` opcode.
/// @param req Incoming `IPC` request message.
/// @param rep Outgoing `IPC` reply message.
/// @param posixBuf Shared `IPC` buffer between `posix.elf` and `vfs.elf`.
/// @param drvBuf Shared `IPC` buffer between `vfs.elf` and `drv.elf`.
/// @return True when `op` was handled by this unit.
/// @satisfies VICTORIOS-CORE-003-06
bool forwardInputOpToDriver(victorios::ipc::VfsOp op, const victorios::ipc::IpcMessage& req,
    victorios::ipc::IpcMessage& rep, victorios::ipc::SharedIpcBuffer* posixBuf,
    victorios::ipc::SharedIpcBuffer* drvBuf) noexcept
{
    victorios::ipc::IpcMessage dReq {};
    victorios::ipc::IpcMessage dRep {};
    if (op == victorios::ipc::VfsOp::InputRead) {
        dReq.label   = static_cast<uint64_t>(victorios::ipc::DriverOp::InputRead);
        dReq.regs[0] = req.regs[0];
    } else if (op == victorios::ipc::VfsOp::InputPoll) {
        dReq.label = static_cast<uint64_t>(victorios::ipc::DriverOp::InputPoll);
    } else {
        return forwardPlatformOpToDriver(op, req, rep, posixBuf, drvBuf);
    }
    if (callDriverIpcWithFailoverRetry(dReq, dRep) != 0LL) {
        rep.regs[0] = static_cast<uint64_t>(victorios::abi::kErrIo);
        return true;
    }
    const int64_t status = static_cast<int64_t>(dRep.regs[0]);
    if ((op == victorios::ipc::VfsOp::InputRead) && (status > 0LL)) {
        const size_t n = static_cast<size_t>(status) < victorios::ipc::kIpcDataMax ? static_cast<size_t>(status)
                                                                                   : victorios::ipc::kIpcDataMax;
        copyBufBytes(posixBuf->data, drvBuf->data, n);
    }
    rep.regs[0] = dRep.regs[0];
    return true;
}
