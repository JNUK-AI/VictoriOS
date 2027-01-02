#pragma once

#include "IronDukeBlkTransport.hpp"
#include "ironduke/boot/RootfsHandoffWire.hpp"
#include "victorios/ipc/Endpoint.hpp"
#include "victorios/ipc/ServiceProtocol.hpp"

#include <stddef.h>
#include <stdint.h>

/// @brief Initialise the static Iron Duke server runtime and attempt volume recovery.
/// @param transport Connected or standby block server transport handle.
/// @param bootDesc Optional verified `ironduke.boot` handoff descriptor from `UEFI`.
/// @return True when the volume recovered cleanly (`Mounted`), false when in standby mode.
/// @satisfies VICTORIOS-IRONDUKE-003-04
bool initIronDukeRuntime(
    IronDukeBlkTransport& transport, const ironduke::boot::RootfsHandoffDescriptor* bootDesc) noexcept;

/// @brief Authenticate and dispatch one incoming `vfs.elf` `IPC` request message.
/// @param workerIdx Zero-based `SMP` worker index (`0..3`).
/// @param vfsBuf Mapped `8192 B` `SharedIpcBuffer` shared with `vfs.elf`.
/// @param req Incoming kernel-badged `IPC` request message.
/// @param rep Outgoing reply message populated for `vfs.elf`.
/// @return True when the server must execute clean shutdown after replying.
/// @satisfies VICTORIOS-IRONDUKE-003-04
bool handleIronDukeIpcMessage(size_t workerIdx, victorios::ipc::SharedIpcBuffer& vfsBuf,
    const victorios::ipc::IpcMessage& req, victorios::ipc::IpcMessage& rep) noexcept;
