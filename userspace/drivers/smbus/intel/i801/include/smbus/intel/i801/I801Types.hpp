#pragma once

#include <stddef.h>
#include <stdint.h>

/// @brief Freestanding Intel I801, C610/X99, and ICH9 SMBus controller driver.
namespace smbus::intel::i801 {

/// @brief Intel PCI vendor identifier for I801 SMBus controllers.
/// @satisfies VICTORIOS-DRV-I801-001-01
inline constexpr uint16_t kI801VendorId = 0x8086U;

/// @brief PCI device identifier for Intel C610/X99 PCH SMBus (`00:1f.3`).
/// @satisfies VICTORIOS-DRV-I801-001-01
inline constexpr uint16_t kI801DeviceIdC610 = 0x8D22U;

/// @brief PCI device identifier for Intel ICH9 SMBus emulated by QEMU.
/// @satisfies VICTORIOS-DRV-I801-001-01
inline constexpr uint16_t kI801DeviceIdIch9 = 0x2930U;

/// @brief Captured ASUSTeK subsystem vendor identifier on host `00:1f.3`.
/// @satisfies VICTORIOS-DRV-I801-001-01
inline constexpr uint16_t kI801SubsysVendorAsus = 0x1043U;

/// @brief Captured ASUSTeK subsystem device identifier on host `00:1f.3`.
/// @satisfies VICTORIOS-DRV-I801-001-01
inline constexpr uint16_t kI801SubsysDeviceAsus = 0x8600U;

/// @brief Byte size of the I801 I/O port aperture mapped by BAR4.
/// @satisfies VICTORIOS-DRV-I801-001-01
inline constexpr uint16_t kI801IoApertureBytes = 0x20U;

/// @brief Alignment mask extracting the 32-byte-aligned I/O base from BAR4.
/// @satisfies VICTORIOS-DRV-I801-001-01
inline constexpr uint32_t kI801IoBarAlignMask = 0xFFE0U;

/// @brief Highest valid 32-byte-aligned x86 I/O port base without wraparound.
/// @satisfies VICTORIOS-DRV-I801-001-01
inline constexpr uint16_t kI801MaxValidIoBase = 0xFFE0U;

/// @brief PCI configuration offset for the 32-bit subsystem identifier register.
/// @satisfies VICTORIOS-DRV-I801-001-02
inline constexpr uint8_t kPciRegSubsysIds = 0x2CU;

/// @brief PCI configuration offset for BAR4 holding the SMBus I/O base (`SMB_BASE`).
/// @satisfies VICTORIOS-DRV-I801-001-02
inline constexpr uint8_t kPciRegBar4 = 0x20U;

/// @brief PCI configuration offset for the SMBus Host Configuration register (`HOSTC`).
/// @satisfies VICTORIOS-DRV-I801-001-02
inline constexpr uint8_t kPciRegHostc = 0x40U;

/// @brief PCI command register bit enabling I/O port space decoding.
/// @satisfies VICTORIOS-DRV-I801-001-02
inline constexpr uint16_t kPciCmdIoSpace = static_cast<unsigned short>(1U << 0U);

/// @brief `HOSTC` bit enabling the SMBus host controller (`HST_EN`).
/// @satisfies VICTORIOS-DRV-I801-001-02
inline constexpr uint8_t kHostcHstEn = 0x01U;

/// @brief `HOSTC` bit routing SMBus interrupts to SMI (`SMB_SMI_EN`).
/// @satisfies VICTORIOS-DRV-I801-001-02
inline constexpr uint8_t kHostcSmbSmiEn = 0x02U;

/// @brief `HOSTC` bit placing the controller into legacy I2C mode (`I2C_EN`).
/// @satisfies VICTORIOS-DRV-I801-001-02
inline constexpr uint8_t kHostcI2cEn = 0x04U;

/// @brief `HOSTC` bit marking SPD EEPROM write disable (`SPD_WD`).
/// @satisfies VICTORIOS-DRV-I801-001-02
inline constexpr uint8_t kHostcSpdWd = 0x10U;

/// @brief Fixed-size metadata record populated from PCI configuration space.
/// @satisfies VICTORIOS-DRV-I801-001-03
struct I801DeviceInfo {
    /// @brief 64-bit BAR0 MMIO base address reported by PCI configuration space.
    /// @satisfies VICTORIOS-DRV-I801-001-03
    uint64_t mmioBar0 { 0ULL };
    /// @brief Packed PCI subsystem identifier (`[31:16]` device, `[15:0]` vendor).
    /// @satisfies VICTORIOS-DRV-I801-001-03
    uint32_t subsystemId { 0U };
    /// @brief PCI vendor identifier.
    /// @satisfies VICTORIOS-DRV-I801-001-03
    uint16_t vendorId { 0U };
    /// @brief PCI device identifier.
    /// @satisfies VICTORIOS-DRV-I801-001-03
    uint16_t deviceId { 0U };
    /// @brief Decoded 32-byte-aligned I/O port base from BAR4.
    /// @satisfies VICTORIOS-DRV-I801-001-03
    uint16_t ioBase { 0U };
    /// @brief Assigned IRQ line byte from PCI configuration space.
    /// @satisfies VICTORIOS-DRV-I801-001-03
    uint8_t irqLine { 0U };
    /// @brief Assigned PCI interrupt pin (`1` to `4`, or `0` for none).
    /// @satisfies VICTORIOS-DRV-I801-001-03
    uint8_t irqPin { 0U };
    /// @brief Sanitised `HOSTC` register value written during probing.
    /// @satisfies VICTORIOS-DRV-I801-001-03
    uint8_t hostc { 0U };
};

static_assert(sizeof(I801DeviceInfo) == 24U, "I801DeviceInfo must be 24 bytes");

/// @brief I/O offset of the Host Status register (`HST_STS`).
/// @satisfies VICTORIOS-DRV-I801-002-01
inline constexpr uint16_t kRegHstSts = 0x00U;

/// @brief I/O offset of the Host Control register (`HST_CNT`).
/// @satisfies VICTORIOS-DRV-I801-002-01
inline constexpr uint16_t kRegHstCnt = 0x02U;

/// @brief I/O offset of the Host Command register (`HST_CMD`).
/// @satisfies VICTORIOS-DRV-I801-002-01
inline constexpr uint16_t kRegHstCmd = 0x03U;

/// @brief I/O offset of the Transmit Target Address register (`XMIT_SLVA`).
/// @satisfies VICTORIOS-DRV-I801-002-01
inline constexpr uint16_t kRegXmitSlva = 0x04U;

/// @brief I/O offset of Host Data 0 register (`HST_D0`).
/// @satisfies VICTORIOS-DRV-I801-002-01
inline constexpr uint16_t kRegHstD0 = 0x05U;

/// @brief I/O offset of Host Data 1 register (`HST_D1`).
/// @satisfies VICTORIOS-DRV-I801-002-01
inline constexpr uint16_t kRegHstD1 = 0x06U;

/// @brief I/O offset of the Host Block Data Byte register (`HOST_BLOCK_DB`).
/// @satisfies VICTORIOS-DRV-I801-002-01
inline constexpr uint16_t kRegHostBlockDb = 0x07U;

/// @brief I/O offset of the Auxiliary Status register (`AUX_STS`).
/// @satisfies VICTORIOS-DRV-I801-002-01
inline constexpr uint16_t kRegAuxSts = 0x0CU;

/// @brief I/O offset of the Auxiliary Control register (`AUX_CTL`).
/// @satisfies VICTORIOS-DRV-I801-002-01
inline constexpr uint16_t kRegAuxCtl = 0x0DU;

/// @brief `HST_STS` bit indicating an active SMBus command (`HOST_BUSY`).
/// @satisfies VICTORIOS-DRV-I801-002-02
inline constexpr uint8_t kHstStsBusy = 0x01U;

/// @brief `HST_STS` bit indicating command completion (`INTR`).
/// @satisfies VICTORIOS-DRV-I801-002-02
inline constexpr uint8_t kHstStsIntr = 0x02U;

/// @brief `HST_STS` bit indicating a target device error or NACK (`DEV_ERR`).
/// @satisfies VICTORIOS-DRV-I801-002-02
inline constexpr uint8_t kHstStsDevErr = 0x04U;

/// @brief `HST_STS` bit indicating bus collision arbitration loss (`BUS_ERR`).
/// @satisfies VICTORIOS-DRV-I801-002-02
inline constexpr uint8_t kHstStsBusErr = 0x08U;

/// @brief `HST_STS` bit indicating a failed or aborted transfer (`FAILED`).
/// @satisfies VICTORIOS-DRV-I801-002-02
inline constexpr uint8_t kHstStsFailed = 0x10U;

/// @brief `HST_STS` hardware ownership semaphore bit (`INUSE_STS`).
/// @satisfies VICTORIOS-DRV-I801-002-02
inline constexpr uint8_t kHstStsInUse = 0x40U;

/// @brief `HST_STS` byte-done status flag for byte-by-byte transfers (`BYTE_DONE`).
/// @satisfies VICTORIOS-DRV-I801-002-02
inline constexpr uint8_t kHstStsByteDone = 0x80U;

/// @brief `HST_STS` terminal completion and error bitmask excluding `INUSE_STS` and `BYTE_DONE`.
/// @satisfies VICTORIOS-DRV-I801-002-02
inline constexpr uint8_t kHstStsTermMask = 0x1EU;

/// @brief Write-one-to-clear mask for `HST_STS` completion, byte-done, and error flags.
/// @satisfies VICTORIOS-DRV-I801-002-02
inline constexpr uint8_t kHstStsClearMask = 0x9EU;

/// @brief `HST_CNT` bit launching the configured SMBus command (`START`).
/// @satisfies VICTORIOS-DRV-I801-002-03
inline constexpr uint8_t kHstCntStart = 0x40U;

/// @brief `HST_CNT` bit aborting an in-flight SMBus command (`KILL`).
/// @satisfies VICTORIOS-DRV-I801-002-03
inline constexpr uint8_t kHstCntKill = 0x02U;

/// @brief `HST_CNT` protocol selector for Quick command.
/// @satisfies VICTORIOS-DRV-I801-002-03
inline constexpr uint8_t kHstCntQuick = 0x00U;

/// @brief `HST_CNT` protocol selector for Byte Read or Write command.
/// @satisfies VICTORIOS-DRV-I801-002-03
inline constexpr uint8_t kHstCntByte = 0x04U;

/// @brief `HST_CNT` protocol selector for Byte Data command.
/// @satisfies VICTORIOS-DRV-I801-002-03
inline constexpr uint8_t kHstCntByteData = 0x08U;

/// @brief `HST_CNT` protocol selector for Word Data command.
/// @satisfies VICTORIOS-DRV-I801-002-03
inline constexpr uint8_t kHstCntWordData = 0x0CU;

/// @brief `HST_CNT` protocol selector for Block Data command.
/// @satisfies VICTORIOS-DRV-I801-002-03
inline constexpr uint8_t kHstCntBlockData = 0x14U;

/// @brief `AUX_STS` bit indicating a PEC CRC mismatch (`CRCE`).
/// @satisfies VICTORIOS-DRV-I801-002-03
inline constexpr uint8_t kAuxStsCrcErr = 0x01U;

/// @brief `AUX_CTL` bit enabling the 32-byte hardware block buffer (`E32B`).
/// @satisfies VICTORIOS-DRV-I801-002-03
inline constexpr uint8_t kAuxCtlE32b = 0x02U;

/// @brief Typed outcome codes returned by Intel I801 SMBus operations.
/// @satisfies VICTORIOS-DRV-I801-002-04
enum class SmbusStatus : uint8_t {
    /// @brief Operation completed without error.
    /// @satisfies VICTORIOS-DRV-I801-002-04
    Ok = 0U,
    /// @brief Controller was not initialised before the call.
    /// @satisfies VICTORIOS-DRV-I801-002-04
    NotInitialized = 1U,
    /// @brief Caller supplied an invalid address, base, or length argument.
    /// @satisfies VICTORIOS-DRV-I801-002-04
    InvalidArgument = 2U,
    /// @brief Hardware `SPD_WD` bit blocked a write to an SPD EEPROM address.
    /// @satisfies VICTORIOS-DRV-I801-002-04
    SpdWriteProtected = 3U,
    /// @brief Bounded polling exhausted before the controller finished.
    /// @satisfies VICTORIOS-DRV-I801-002-04
    Timeout = 4U,
    /// @brief Target reported a protocol error, NACK, or invalid byte count.
    /// @satisfies VICTORIOS-DRV-I801-002-04
    DeviceError = 5U,
    /// @brief Bus collision or arbitration loss aborted the transfer.
    /// @satisfies VICTORIOS-DRV-I801-002-04
    BusCollision = 6U,
    /// @brief Hardware flagged `FAILED` or a PEC CRC mismatch.
    /// @satisfies VICTORIOS-DRV-I801-002-04
    PecOrKillError = 7U,
};

/// @brief Lowest valid 7-bit SMBus target address excluding reserved slots.
/// @satisfies VICTORIOS-DRV-I801-002-05
inline constexpr uint8_t kSmbusMinTargetAddr = 0x08U;

/// @brief Highest valid 7-bit SMBus target address excluding reserved slots.
/// @satisfies VICTORIOS-DRV-I801-002-05
inline constexpr uint8_t kSmbusMaxTargetAddr = 0x77U;

/// @brief Lowest 7-bit memory SPD EEPROM address protected by `SPD_WD`.
/// @satisfies VICTORIOS-DRV-I801-002-05
inline constexpr uint8_t kSpdMinTargetAddr = 0x50U;

/// @brief Highest 7-bit memory SPD EEPROM address protected by `SPD_WD`.
/// @satisfies VICTORIOS-DRV-I801-002-05
inline constexpr uint8_t kSpdMaxTargetAddr = 0x57U;

/// @brief Maximum SMBus block payload length in bytes (`SMBus 2.0`).
/// @satisfies VICTORIOS-DRV-I801-002-05
inline constexpr size_t kSmbusMaxBlockBytes = 32U;

/// @brief Default static polling bound for hardware busy and completion waits.
/// @satisfies VICTORIOS-DRV-I801-002-05
inline constexpr uint32_t kI801MaxPollIters = 100000U;

/// @brief Fixed-capacity payload container for SMBus block reads.
/// @satisfies VICTORIOS-DRV-I801-002-05
struct SmbusBlockBuffer {
    /// @brief Received payload bytes in transfer order.
    /// @satisfies VICTORIOS-DRV-I801-002-05
    uint8_t bytes[kSmbusMaxBlockBytes] {};
    /// @brief Number of valid bytes stored in `bytes` (`0` to `32`).
    /// @satisfies VICTORIOS-DRV-I801-002-05
    uint8_t length { 0U };
};

static_assert(sizeof(SmbusBlockBuffer) == 33U, "SmbusBlockBuffer must be 33 bytes");

/// @brief Check whether a PCI vendor and device pair is supported by this driver.
/// @param vendorId 16-bit PCI vendor identifier.
/// @param deviceId 16-bit PCI device identifier.
/// @return True for Intel C610/X99 (`8086:8d22`) and ICH9 (`8086:2930`).
/// @satisfies VICTORIOS-DRV-I801-001-04
[[nodiscard]] bool isSupportedDeviceId(uint16_t vendorId, uint16_t deviceId) noexcept;

/// @brief Validate that an I/O base address fits a non-zero 32-byte window.
/// @param ioBase Candidate 16-bit I/O port base address.
/// @return True when aligned to 32 bytes and free of 16-bit wraparound.
/// @satisfies VICTORIOS-DRV-I801-001-04
[[nodiscard]] bool isValidIoBase(uint16_t ioBase) noexcept;

/// @brief Decode BAR4 into a validated 16-bit SMBus I/O base address.
/// @param rawBar4 Raw 32-bit BAR4 register value read from PCI config space.
/// @return Aligned 16-bit I/O base address, or `0` when invalid.
/// @satisfies VICTORIOS-DRV-I801-001-04
[[nodiscard]] uint16_t decodeIoBar4(uint32_t rawBar4) noexcept;

/// @brief Enable host mode while clearing SMI routing and legacy I2C bits in `HOSTC`.
/// @param rawHostc Existing 8-bit `HOSTC` register value.
/// @return Sanitised `HOSTC` register value with `HST_EN` set.
/// @satisfies VICTORIOS-DRV-I801-001-04
[[nodiscard]] uint8_t sanitiseHostc(uint8_t rawHostc) noexcept;

/// @brief Validate a 7-bit SMBus target address against the usable range.
/// @param targetAddr Candidate 7-bit target address.
/// @return True when within `0x08` through `0x77` inclusive.
/// @satisfies VICTORIOS-DRV-I801-002-06
[[nodiscard]] bool isValidTargetAddress(uint8_t targetAddr) noexcept;

/// @brief Check whether `SPD_WD` forbids a write to the given target address.
/// @param targetAddr 7-bit target address.
/// @param isWrite True for write operations and false for reads.
/// @param spdWriteDisabled True when hardware `HOSTC.SPD_WD` is asserted.
/// @return True when the write targets an SPD EEPROM while write-protected.
/// @satisfies VICTORIOS-DRV-I801-002-06
[[nodiscard]] bool isSpdWriteBlocked(uint8_t targetAddr, bool isWrite, bool spdWriteDisabled) noexcept;

/// @brief Encode a 7-bit target address and direction flag for `XMIT_SLVA`.
/// @param targetAddr 7-bit target address.
/// @param isRead True for read direction and false for write direction.
/// @return Encoded 8-bit `XMIT_SLVA` register value.
/// @satisfies VICTORIOS-DRV-I801-002-06
[[nodiscard]] uint8_t encodeTargetAddress(uint8_t targetAddr, bool isRead) noexcept;

/// @brief Map raw `HST_STS` and `AUX_STS` bits to a typed status outcome.
/// @param hstSts Raw `HST_STS` register value.
/// @param auxSts Raw `AUX_STS` register value.
/// @return Highest-precedence `SmbusStatus` outcome.
/// @satisfies VICTORIOS-DRV-I801-002-06
[[nodiscard]] SmbusStatus classifyTransferStatus(uint8_t hstSts, uint8_t auxSts) noexcept;

} // namespace smbus::intel::i801
