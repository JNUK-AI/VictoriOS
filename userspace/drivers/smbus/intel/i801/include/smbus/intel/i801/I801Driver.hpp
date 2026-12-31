#pragma once

#include "smbus/intel/i801/I801Types.hpp"
#include "victorios/hal/Pci.hpp"
#include "victorios/hal/PortIo.hpp"
#include "victorios/types/Freestanding.hpp"

#include <stddef.h>
#include <stdint.h>

namespace smbus::intel::i801 {

/// @brief Probe one PCI function for an Intel I801 SMBus controller and enable I/O decoding.
/// @tparam PciIo 32-bit PCI configuration port transport satisfying `PortIo32Device`.
/// @param bus Zero-based PCI bus number.
/// @param device Zero-based PCI device slot.
/// @param function Zero-based PCI function number.
/// @param outInfo Destination metadata structure populated on success.
/// @return True when a supported controller with a valid BAR4 aperture is found.
/// @satisfies VICTORIOS-DRV-I801-003-01
template <victorios::hal::PortIo32Device PciIo>
[[nodiscard]] bool probeI801Pci(uint8_t bus, uint8_t device, uint8_t function, I801DeviceInfo& outInfo) noexcept
{
    using Pci = victorios::hal::PciConfigSpace<PciIo>;
    outInfo   = I801DeviceInfo {};
    if ((device >= 32U) || (function >= 8U)) {
        return false;
    }
    const uint32_t i = Pci::readConfig32(bus, device, function, victorios::hal::kPciRegVendorDevice);
    const uint16_t v = static_cast<uint16_t>(i & 0xFFFFU);
    const uint16_t d = static_cast<uint16_t>(i >> 16U);
    if (!isSupportedDeviceId(v, d)) {
        return false;
    }

    const uint32_t rawBar4 = Pci::readConfig32(bus, device, function, kPciRegBar4);
    const uint16_t ioBase  = decodeIoBar4(rawBar4);
    if (ioBase == 0U) {
        return false;
    }

    const uint64_t mmioBar0 = Pci::readBar0(bus, device, function);
    const uint32_t subsys   = Pci::readConfig32(bus, device, function, kPciRegSubsysIds);
    const uint32_t irqReg   = Pci::readConfig32(bus, device, function, victorios::hal::kPciRegInterrupt);
    const uint32_t cmdReg   = Pci::readConfig32(bus, device, function, victorios::hal::kPciRegCommandStatus);
    const uint32_t enable   = static_cast<uint32_t>(kPciCmdIoSpace)
        | ((mmioBar0 != 0ULL) ? static_cast<uint32_t>(victorios::hal::kPciCmdMemorySpace) : 0U);
    Pci::writeConfig32(bus, device, function, victorios::hal::kPciRegCommandStatus, (cmdReg & 0x0000FFFFU) | enable);

    const uint32_t hostcDword = Pci::readConfig32(bus, device, function, kPciRegHostc);
    const uint8_t cleanHostc  = sanitiseHostc(static_cast<uint8_t>(hostcDword & 0xFFU));
    Pci::writeConfig32(bus, device, function, kPciRegHostc, (hostcDword & 0xFFFFFF00U) | cleanHostc);

    outInfo = I801DeviceInfo {
        .mmioBar0    = mmioBar0,
        .subsystemId = subsys,
        .vendorId    = v,
        .deviceId    = d,
        .ioBase      = ioBase,
        .irqLine     = static_cast<uint8_t>(irqReg & 0xFFU),
        .irqPin      = static_cast<uint8_t>((irqReg >> 8U) & 0xFFU),
        .hostc       = cleanHostc,
    };
    return true;
}

/// @brief Concept-parameterised freestanding Intel I801 SMBus host controller driver.
/// @tparam Io 8-bit x86 port I/O transport satisfying `PortIoDevice`.
/// @tparam MaxPollIters Static upper bound on status polling iterations.
/// @satisfies VICTORIOS-DRV-I801-003-01
template <victorios::hal::PortIoDevice Io, uint32_t MaxPollIters = kI801MaxPollIters> class I801Driver final {
    static_assert(MaxPollIters > 0U, "MaxPollIters must be greater than zero");

public:
    /// @brief Construct an uninitialised controller instance.
    /// @satisfies VICTORIOS-DRV-I801-003-01
    constexpr I801Driver() noexcept = default;

    /// @brief Validate the I/O aperture, confirm idle state, and clear stale flags.
    /// @param ioBase 32-byte-aligned SMBus I/O base address from BAR4.
    /// @param spdWriteDisabled True when hardware `HOSTC.SPD_WD` protects SPD writes.
    /// @return True when the controller is idle and ready for transfers.
    /// @satisfies VICTORIOS-DRV-I801-003-01
    [[nodiscard]] bool initialize(uint16_t ioBase, bool spdWriteDisabled = false) noexcept
    {
        m_initialized      = false;
        m_ioBase           = 0U;
        m_spdWriteDisabled = false;
        if (!isValidIoBase(ioBase)) {
            return false;
        }
        m_ioBase = ioBase;
        if (!waitForHostIdle()) {
            // misra-cpp23-exempt: MISRA-M23-039 (best-effort-cleanup) - best-effort abort cleanup
            (void)abortTransaction();
            if (!waitForHostIdle()) {
                m_ioBase = 0U;
                return false;
            }
        }
        Io::writeByte(static_cast<uint16_t>(m_ioBase + kRegAuxCtl), 0U);
        clearStatusFlags();
        // Reading HST_STS inside waitForHostIdle() latches INUSE_STS on hardware.
        Io::writeByte(static_cast<uint16_t>(m_ioBase + kRegHstSts), kHstStsInUse);
        m_spdWriteDisabled = spdWriteDisabled;
        m_initialized      = true;
        return true;
    }

    /// @brief Initialise the controller directly from discovered PCI metadata.
    /// @param info Validated controller metadata returned by `probeI801Pci`.
    /// @return True when the controller passes validation and reaches idle state.
    /// @satisfies VICTORIOS-DRV-I801-003-01
    [[nodiscard]] bool initializeFromPci(const I801DeviceInfo& info) noexcept
    {
        if (!isSupportedDeviceId(info.vendorId, info.deviceId)) {
            return false;
        }
        return initialize(info.ioBase, (static_cast<uint32_t>(info.hostc) & static_cast<uint32_t>(kHostcSpdWd)) != 0U);
    }

    /// @brief Return whether the controller completed initialisation cleanly.
    /// @return True when transfers are permitted.
    /// @satisfies VICTORIOS-DRV-I801-003-01
    [[nodiscard]] constexpr bool isInitialized() const noexcept
    {
        return m_initialized;
    }

    /// @brief Return the active SMBus I/O port base address.
    /// @return Configured 16-bit I/O base address, or `0` when uninitialised.
    /// @satisfies VICTORIOS-DRV-I801-003-01
    [[nodiscard]] constexpr uint16_t ioBase() const noexcept
    {
        return m_ioBase;
    }

    /// @brief Return whether `SPD_WD` write protection is active.
    /// @return True when writes to addresses `0x50` through `0x57` are blocked.
    /// @satisfies VICTORIOS-DRV-I801-003-01
    [[nodiscard]] constexpr bool isSpdWriteDisabled() const noexcept
    {
        return m_spdWriteDisabled;
    }

    /// @brief Issue an SMBus Quick Command carrying only the direction bit.
    /// @param targetAddr 7-bit target address.
    /// @param isRead True for Quick Read and false for Quick Write.
    /// @return Outcome status code.
    /// @satisfies VICTORIOS-DRV-I801-003-02
    [[nodiscard]] SmbusStatus quickCommand(uint8_t targetAddr, bool isRead) const noexcept
    {
        const SmbusStatus prep = prepareTarget(targetAddr, isRead, 0U, false);
        if (prep != SmbusStatus::Ok) {
            return prep;
        }
        return executeTransaction(kHstCntQuick);
    }

    /// @brief Receive one byte without a command code.
    /// @param targetAddr 7-bit target address.
    /// @param outValue Destination byte cleared to zero on error.
    /// @return Outcome status code.
    /// @satisfies VICTORIOS-DRV-I801-003-02
    [[nodiscard]] SmbusStatus readByte(uint8_t targetAddr, uint8_t& outValue) const noexcept
    {
        outValue               = 0U;
        const SmbusStatus prep = prepareTarget(targetAddr, true, 0U, false);
        if (prep != SmbusStatus::Ok) {
            return prep;
        }
        const SmbusStatus st = executeTransaction(kHstCntByte);
        if (st == SmbusStatus::Ok) {
            outValue = Io::readByte(static_cast<uint16_t>(m_ioBase + kRegHstD0));
        }
        return st;
    }

    /// @brief Send one byte without a command code.
    /// @param targetAddr 7-bit target address.
    /// @param value Byte payload written to `HST_CMD`.
    /// @return Outcome status code.
    /// @satisfies VICTORIOS-DRV-I801-003-02
    [[nodiscard]] SmbusStatus writeByte(uint8_t targetAddr, uint8_t value) const noexcept
    {
        const SmbusStatus prep = prepareTarget(targetAddr, false, value, true);
        if (prep != SmbusStatus::Ok) {
            return prep;
        }
        return executeTransaction(kHstCntByte);
    }

    /// @brief Read one register byte selected by `command`.
    /// @param targetAddr 7-bit target address.
    /// @param command Register or command byte sent before the read.
    /// @param outValue Destination byte cleared to zero on error.
    /// @return Outcome status code.
    /// @satisfies VICTORIOS-DRV-I801-003-02
    [[nodiscard]] SmbusStatus readByteData(uint8_t targetAddr, uint8_t command, uint8_t& outValue) const noexcept
    {
        outValue               = 0U;
        const SmbusStatus prep = prepareTarget(targetAddr, true, command, true);
        if (prep != SmbusStatus::Ok) {
            return prep;
        }
        const SmbusStatus st = executeTransaction(kHstCntByteData);
        if (st == SmbusStatus::Ok) {
            outValue = Io::readByte(static_cast<uint16_t>(m_ioBase + kRegHstD0));
        }
        return st;
    }

    /// @brief Write one register byte selected by `command`.
    /// @param targetAddr 7-bit target address.
    /// @param command Register or command byte.
    /// @param value Byte payload stored in `HST_D0`.
    /// @return Outcome status code.
    /// @satisfies VICTORIOS-DRV-I801-003-02
    [[nodiscard]] SmbusStatus writeByteData(uint8_t targetAddr, uint8_t command, uint8_t value) const noexcept
    {
        const SmbusStatus prep = prepareTarget(targetAddr, false, command, true);
        if (prep != SmbusStatus::Ok) {
            return prep;
        }
        Io::writeByte(static_cast<uint16_t>(m_ioBase + kRegHstD0), value);
        return executeTransaction(kHstCntByteData);
    }

    /// @brief Read one little-endian 16-bit word selected by `command`.
    /// @param targetAddr 7-bit target address.
    /// @param command Register or command byte.
    /// @param outValue Destination 16-bit word cleared to zero on error.
    /// @return Outcome status code.
    /// @satisfies VICTORIOS-DRV-I801-003-02
    [[nodiscard]] SmbusStatus readWordData(uint8_t targetAddr, uint8_t command, uint16_t& outValue) const noexcept
    {
        outValue               = 0U;
        const SmbusStatus prep = prepareTarget(targetAddr, true, command, true);
        if (prep != SmbusStatus::Ok) {
            return prep;
        }
        const SmbusStatus st = executeTransaction(kHstCntWordData);
        if (st == SmbusStatus::Ok) {
            const uint8_t lo = Io::readByte(static_cast<uint16_t>(m_ioBase + kRegHstD0));
            const uint8_t hi = Io::readByte(static_cast<uint16_t>(m_ioBase + kRegHstD1));
            outValue         = static_cast<uint16_t>(static_cast<uint32_t>(lo) | (static_cast<uint32_t>(hi) << 8U));
        }
        return st;
    }

    /// @brief Write one little-endian 16-bit word selected by `command`.
    /// @param targetAddr 7-bit target address.
    /// @param command Register or command byte.
    /// @param value 16-bit payload split across `HST_D0` (LSB) and `HST_D1` (MSB).
    /// @return Outcome status code.
    /// @satisfies VICTORIOS-DRV-I801-003-02
    [[nodiscard]] SmbusStatus writeWordData(uint8_t targetAddr, uint8_t command, uint16_t value) const noexcept
    {
        const SmbusStatus prep = prepareTarget(targetAddr, false, command, true);
        if (prep != SmbusStatus::Ok) {
            return prep;
        }
        Io::writeByte(static_cast<uint16_t>(m_ioBase + kRegHstD0), static_cast<uint8_t>(value & 0xFFU));
        Io::writeByte(static_cast<uint16_t>(m_ioBase + kRegHstD1),
            static_cast<uint8_t>((static_cast<uint32_t>(value) >> 8U) & 0xFFU));
        return executeTransaction(kHstCntWordData);
    }

    /// @brief Read a bounded SMBus block (`1` to `32` bytes) using the `E32B` buffer.
    /// @param targetAddr 7-bit target address.
    /// @param command Register or command byte.
    /// @param outBlock Destination buffer zeroed before transfer and on error.
    /// @return Outcome status code.
    /// @satisfies VICTORIOS-DRV-I801-003-03
    [[nodiscard]] SmbusStatus readBlockData(
        uint8_t targetAddr, uint8_t command, SmbusBlockBuffer& outBlock) const noexcept
    {
        outBlock               = SmbusBlockBuffer {};
        const SmbusStatus prep = prepareTarget(targetAddr, true, command, true);
        if (prep != SmbusStatus::Ok) {
            return prep;
        }
        Io::writeByte(static_cast<uint16_t>(m_ioBase + kRegAuxCtl), kAuxCtlE32b);
        // misra-cpp23-exempt: MISRA-M23-039 (best-effort-cleanup) - best-effort notification, register read, or cleanup
        (void)Io::readByte(static_cast<uint16_t>(m_ioBase + kRegHstCnt));
        const SmbusStatus st = executeTransaction(kHstCntBlockData);
        SmbusStatus finalSt  = st;
        if (st == SmbusStatus::Ok) {
            const uint8_t len = Io::readByte(static_cast<uint16_t>(m_ioBase + kRegHstD0));
            if ((len == 0U) || (len > kSmbusMaxBlockBytes)) {
                finalSt = SmbusStatus::DeviceError;
            } else {
                outBlock.length = len;
                for (uint8_t i = 0U; i < len; ++i) {
                    outBlock.bytes[i] = Io::readByte(static_cast<uint16_t>(m_ioBase + kRegHostBlockDb));
                }
            }
        }
        Io::writeByte(static_cast<uint16_t>(m_ioBase + kRegAuxCtl), 0U);
        return finalSt;
    }

    /// @brief Write a bounded SMBus block (`1` to `32` bytes) using the `E32B` buffer.
    /// @param targetAddr 7-bit target address.
    /// @param command Register or command byte.
    /// @param payload Source byte slice (`1` to `32` bytes).
    /// @return Outcome status code.
    /// @satisfies VICTORIOS-DRV-I801-003-03
    [[nodiscard]] SmbusStatus writeBlockData(
        uint8_t targetAddr, uint8_t command, victorios::types::Span<const uint8_t> payload) const noexcept
    {
        if (payload.empty() || (payload.size() > kSmbusMaxBlockBytes)) {
            return SmbusStatus::InvalidArgument;
        }
        const SmbusStatus prep = prepareTarget(targetAddr, false, command, true);
        if (prep != SmbusStatus::Ok) {
            return prep;
        }
        Io::writeByte(static_cast<uint16_t>(m_ioBase + kRegAuxCtl), kAuxCtlE32b);
        Io::writeByte(static_cast<uint16_t>(m_ioBase + kRegHstD0), static_cast<uint8_t>(payload.size()));
        // misra-cpp23-exempt: MISRA-M23-039 (best-effort-cleanup) - best-effort notification, register read, or cleanup
        (void)Io::readByte(static_cast<uint16_t>(m_ioBase + kRegHstCnt));
        for (size_t i = 0U; i < payload.size(); ++i) {
            Io::writeByte(static_cast<uint16_t>(m_ioBase + kRegHostBlockDb), payload[i]);
        }
        const SmbusStatus st = executeTransaction(kHstCntBlockData);
        Io::writeByte(static_cast<uint16_t>(m_ioBase + kRegAuxCtl), 0U);
        return st;
    }

    /// @brief Acquire the hardware `INUSE_STS` semaphore when currently free.
    /// @return True when ownership was acquired by this caller.
    /// @satisfies VICTORIOS-DRV-I801-003-03
    [[nodiscard]] bool acquireBusSemaphore() const noexcept
    {
        if (!m_initialized) {
            return false;
        }
        const uint32_t sts = static_cast<uint32_t>(Io::readByte(static_cast<uint16_t>(m_ioBase + kRegHstSts)));
        return (sts & static_cast<uint32_t>(kHstStsInUse)) == 0U;
    }

    /// @brief Release the hardware `INUSE_STS` semaphore via write-one-to-clear.
    /// @satisfies VICTORIOS-DRV-I801-003-03
    void releaseBusSemaphore() const noexcept
    {
        if (!m_initialized) {
            return;
        }
        Io::writeByte(static_cast<uint16_t>(m_ioBase + kRegHstSts), kHstStsInUse);
    }

private:
    /// @brief Validate caller inputs, idle state, and program `XMIT_SLVA` and `HST_CMD`.
    /// @param targetAddr 7-bit target address.
    /// @param isRead True for read operations and false for writes.
    /// @param command Optional command byte.
    /// @param writeCmd True when the transfer writes `command` to `HST_CMD`.
    /// @return `SmbusStatus::Ok` when ready to launch, or an error status.
    /// @satisfies VICTORIOS-DRV-I801-003-04
    [[nodiscard]] SmbusStatus prepareTarget(
        uint8_t targetAddr, bool isRead, uint8_t command, bool writeCmd) const noexcept
    {
        if (!m_initialized) {
            return SmbusStatus::NotInitialized;
        }
        if (!isValidTargetAddress(targetAddr)) {
            return SmbusStatus::InvalidArgument;
        }
        if (isSpdWriteBlocked(targetAddr, !isRead, m_spdWriteDisabled)) {
            return SmbusStatus::SpdWriteProtected;
        }
        if (!waitForHostIdle()) {
            return SmbusStatus::Timeout;
        }
        clearStatusFlags();
        Io::writeByte(static_cast<uint16_t>(m_ioBase + kRegXmitSlva), encodeTargetAddress(targetAddr, isRead));
        if (writeCmd) {
            Io::writeByte(static_cast<uint16_t>(m_ioBase + kRegHstCmd), command);
        }
        return SmbusStatus::Ok;
    }

    /// @brief Poll `HST_STS.HOST_BUSY` until cleared within `MaxPollIters`.
    /// @return True once the host controller is idle.
    /// @satisfies VICTORIOS-DRV-I801-003-04
    [[nodiscard]] bool waitForHostIdle() const noexcept
    {
        for (uint32_t i = 0U; i < MaxPollIters; ++i) {
            if ((Io::readByte(static_cast<uint16_t>(m_ioBase + kRegHstSts)) & kHstStsBusy) == 0U) {
                return true;
            }
        }
        return false;
    }

    /// @brief Start an SMBus protocol command, poll for completion, and clear status.
    /// @param protocol Protocol selector bits placed into `HST_CNT`.
    /// @return Classified `SmbusStatus` result.
    /// @satisfies VICTORIOS-DRV-I801-003-04
    [[nodiscard]] SmbusStatus executeTransaction(uint8_t protocol) const noexcept
    {
        const uint8_t startCmd
            = static_cast<uint8_t>(static_cast<uint32_t>(protocol) | static_cast<uint32_t>(kHstCntStart));
        Io::writeByte(static_cast<uint16_t>(m_ioBase + kRegHstCnt), startCmd);
        for (uint32_t i = 0U; i < MaxPollIters; ++i) {
            const uint8_t hstSts = Io::readByte(static_cast<uint16_t>(m_ioBase + kRegHstSts));
            const uint32_t h     = static_cast<uint32_t>(hstSts);
            if ((h & static_cast<uint32_t>(kHstStsBusy)) != 0U) {
                continue;
            }
            const uint8_t auxSts = Io::readByte(static_cast<uint16_t>(m_ioBase + kRegAuxSts));
            const uint32_t a     = static_cast<uint32_t>(auxSts);
            const bool done      = ((h & static_cast<uint32_t>(kHstStsTermMask)) != 0U)
                || ((a & static_cast<uint32_t>(kAuxStsCrcErr)) != 0U);
            if (done) {
                clearStatusFlags();
                return classifyTransferStatus(hstSts, auxSts);
            }
        }
        // misra-cpp23-exempt: MISRA-M23-039 (best-effort-cleanup) - best-effort notification, register read, or cleanup
        (void)abortTransaction();
        return SmbusStatus::Timeout;
    }

    /// @brief Issue `HST_CNT.KILL` and clear status flags after a stalled transfer.
    /// @return True when `HOST_BUSY` cleared after the abort pulse.
    /// @satisfies VICTORIOS-DRV-I801-003-04
    [[nodiscard]] bool abortTransaction() const noexcept
    {
        Io::writeByte(static_cast<uint16_t>(m_ioBase + kRegHstCnt), kHstCntKill);
        const bool idle = waitForHostIdle();
        Io::writeByte(static_cast<uint16_t>(m_ioBase + kRegHstCnt), 0U);
        clearStatusFlags();
        return idle;
    }

    /// @brief Clear latched `HST_STS` and `AUX_STS` error and completion flags.
    /// @satisfies VICTORIOS-DRV-I801-003-04
    void clearStatusFlags() const noexcept
    {
        Io::writeByte(static_cast<uint16_t>(m_ioBase + kRegHstSts), kHstStsClearMask);
        Io::writeByte(static_cast<uint16_t>(m_ioBase + kRegAuxSts), kAuxStsCrcErr);
    }

    /// @brief Active 32-byte-aligned SMBus I/O port base address.
    /// @satisfies VICTORIOS-DRV-I801-003-04
    uint16_t m_ioBase { 0U };
    /// @brief True when hardware `HOSTC.SPD_WD` protects SPD EEPROM writes.
    /// @satisfies VICTORIOS-DRV-I801-003-04
    bool m_spdWriteDisabled { false };
    /// @brief True after successful initialisation.
    /// @satisfies VICTORIOS-DRV-I801-003-04
    bool m_initialized { false };
};

} // namespace smbus::intel::i801
