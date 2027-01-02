#pragma once

#include "PosixInternal.hpp"
#include "victorios/ipc/SvcProtocol.hpp"

#include <stddef.h>

/// @brief Return true when `op` is a privileged `svc.elf -> posix.elf` bridge opcode.
/// @param op Incoming `PosixOp` value.
/// @return True when `op` requires `kSvcCallerBadge`.
/// @satisfies VICTORIOS-SVC-003-03
constexpr bool isSvcBridgeOp(victorios::ipc::PosixOp op) noexcept
{
    return (op == victorios::ipc::PosixOp::SvcSpawnConfined) || (op == victorios::ipc::PosixOp::SvcSignalReap)
        || (op == victorios::ipc::PosixOp::SvcPreBindSocket);
}

/// @brief Map the optional `posix <-> svc` shared 8 kB IPC buffer when `svc.elf` is present.
/// @satisfies VICTORIOS-SVC-003-03
void initPosixSvcChannel() noexcept;

/// @brief Dispatch badged `svc.elf -> posix.elf` execution bridge opcodes.
/// @param op Incoming `PosixOp` value.
/// @param ctx Active POSIX request context.
/// @return True when `op` matched a service bridge opcode.
/// @satisfies VICTORIOS-SVC-003-03
bool dispatchSvcBridgeOp(victorios::ipc::PosixOp op, RequestContext& ctx) noexcept;

/// @brief Query `svc.elf` telemetry and format `/proc/services` into `out`.
/// @param out Destination character buffer.
/// @param cap Byte capacity of `out`.
/// @return Formatted byte length excluding null terminator.
/// @satisfies VICTORIOS-SVC-003-03
size_t renderServicesProcFile(char* out, size_t cap) noexcept;

/// @brief Forward graceful reverse-topological shutdown to `svc.elf` when active.
/// @satisfies VICTORIOS-SVC-003-03
void shutdownSvcServer() noexcept;
