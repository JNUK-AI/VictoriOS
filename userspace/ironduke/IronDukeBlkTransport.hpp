#pragma once

#include "ironduke/ipc/BlkIpcAdapter.hpp"
#include "victorios/ipc/ServiceProtocol.hpp"

#include <stddef.h>
#include <stdint.h>

/// @brief Callback transport state connecting `ironduke::ipc::BlkIpcAdapter` to `blk.elf`.
/// @satisfies VICTORIOS-IRONDUKE-003-02
struct IronDukeBlkTransport {
    /// @brief Mapped `8192 B` `SharedIpcBuffer` shared with `blk.elf` (`kIronDukeBlkBufAddr`).
    victorios::ipc::SharedIpcBuffer* ipcBuf { nullptr };
    /// @brief Total logical `512 B` sectors reported by `blk.elf`.
    uint64_t totalSectors { 0ULL };
    /// @brief `AHCI` port selector (`0` for caller default, or `portIndex + 1`).
    uint64_t portSelector { 0ULL };
    /// @brief Active `AHCI` port index reported by `BlkOp::Info`.
    uint8_t activePortIndex { 0U };
    /// @brief True once `BlkOp::Info` succeeded and `blk.elf` is reachable.
    bool connected { false };
};

/// @brief Probe `blk.elf` on CNode slot `3U` and bind `transport` into `adapter`.
/// @param transport Persistent transport state owned by `ironduke.elf`.
/// @param ipcBuf Mapped `kIronDukeBlkBufAddr` buffer shared with `blk.elf`.
/// @param portSelector Zero for default Iron Duke port, or `portIndex + 1`.
/// @param adapter Output `ironduke::ipc::BlkIpcAdapter` wired to `transport` callbacks.
/// @return True when `blk.elf` reported a live disk ready for `4096 B` block transfers.
/// @satisfies VICTORIOS-IRONDUKE-003-02
bool initIronDukeBlkTransport(IronDukeBlkTransport& transport, victorios::ipc::SharedIpcBuffer* ipcBuf,
    uint64_t portSelector, ironduke::ipc::BlkIpcAdapter& adapter) noexcept;
