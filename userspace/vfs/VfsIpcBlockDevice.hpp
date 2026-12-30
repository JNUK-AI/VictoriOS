#pragma once

#include "victorios/fs/Ext2Fs.hpp"
#include "victorios/ipc/ServiceProtocol.hpp"

#include <stddef.h>
#include <stdint.h>

/// @brief Maximum byte count per `SharedIpcBuffer` sector call to `blk.elf`.
/// @satisfies VICTORIOS-SRV-VFS-002-01
inline constexpr uint32_t kIpcBlkMaxSectors = static_cast<uint32_t>(victorios::ipc::kIpcDataMax / 512U);

/// @brief Byte size of one hardware disk sector.
/// @satisfies VICTORIOS-SRV-VFS-002-01
inline constexpr size_t kIpcBlkSectorBytes = 512U;

/// @brief `BlockDevice` adapter forwarding 512-byte sector I/O over `blk.elf` `IPC` (`slot 5`).
/// @satisfies VICTORIOS-SRV-VFS-002-01
class IpcBlockDevice {
public:
    /// @brief Construct an uninitialised `IpcBlockDevice` handle.
    constexpr IpcBlockDevice() noexcept = default;
    /// @brief Query `blk.elf` via `BlkOp::Info` and bind `buf` for sector transfers.
    /// @param buf Mapped `kVfsBlkBufAddr` transfer buffer shared with `blk.elf`.
    /// @return True when an initialised disk responded.
    bool initialize(victorios::ipc::SharedIpcBuffer* const buf) noexcept;
    /// @brief Read `count` 512-byte sectors starting at `lba` into `dst`.
    /// @param lba Zero-based starting logical sector index.
    /// @param count Sector count to read.
    /// @param dst Destination byte span.
    /// @return True when all chunked calls succeeded.
    bool readSectors(uint64_t lba, uint32_t count, victorios::types::Span<uint8_t> dst) const noexcept;
    /// @brief Write `count` 512-byte sectors from `src` starting at `lba`.
    /// @param lba Zero-based starting logical sector index.
    /// @param count Sector count to write.
    /// @param src Source byte span.
    /// @return True when all chunked calls succeeded.
    bool writeSectors(uint64_t lba, uint32_t count, victorios::types::Span<const uint8_t> src) noexcept;
    /// @brief Flush volatile disk caches on `blk.elf`.
    /// @return True when `BlkOp::Flush` succeeded.
    bool flush() const noexcept;
    /// @brief Return total block capacity in 512-byte sectors.
    /// @return Sector count, or zero when uninitialised.
    uint64_t sectorCount() const noexcept;
    /// @brief Return whether `blk.elf` reported a live disk.
    /// @return True after successful `initialize()`.
    bool isInitialized() const noexcept;

private:
    /// @brief Shared `kVfsBlkBufAddr` transfer page pointer.
    victorios::ipc::SharedIpcBuffer* m_buf { nullptr };
    /// @brief Total 512-byte sectors exposed by `blk.elf`.
    uint64_t m_sectorCount { 0ULL };
    /// @brief Initialisation state flag.
    bool m_initialized { false };
};

static_assert(victorios::fs::BlockDevice<IpcBlockDevice>);
