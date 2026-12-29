#include "DriverInternal.hpp"
#include "audio/generic/hda/HdaDriver.hpp"
#include "smbus/intel/i801/I801Driver.hpp"
#include "usb/generic/ehci/EhciDriver.hpp"
#include "usb/generic/xhci/XhciDriver.hpp"
#include "victorios/hal/LocalApic.hpp"

#include <stddef.h>
#include <stdint.h>

/// @brief Initialise Intel `I801`/`ICH9` `SMBus` and read one byte from an attached `SPD` `EEPROM`.
/// @param info Read-only platform device metadata snapshot.
/// @satisfies VICTORIOS-SRV-DRV-001-09
static void initPlatformI801(const victorios::ipc::PlatformDeviceInfo& info) noexcept
{
    if ((info.presentMask & 0x01U) == 0U)
        return;
    smbus::intel::i801::I801Driver<Ring3I801PortIo> smbus;
    if (!smbus.initialize(info.i801IoBase, info.i801SpdWriteDisabled != 0U))
        return;
    bool spdOk = false;
    for (uint8_t addr = 0x50U; addr <= 0x57U; ++addr) {
        uint8_t val = 0U;
        if (smbus.readByteData(addr, 0U, val) == smbus::intel::i801::SmbusStatus::Ok) {
            spdOk = true;
            break;
        }
    }
    if (spdOk) {
        static const char kOk[] = "[VICTORIOS] Drv i801_smbus: OK\n";
        (void)victorios::user::sysWriteDebug(kOk, sizeof(kOk) - 1U);
    }
}

/// @brief Wait for No-Op and Enable Slot command completion events on `xHCI`.
/// @param xhci Initialised `xHCI` controller instance.
/// @return True when both commands succeeded and allocated a non-zero slot.
/// @satisfies VICTORIOS-SRV-DRV-001-09
static bool verifyXhciCommands(usb::generic::xhci::XhciDriver<victorios::hal::VolatileMmio, 4096U>& xhci) noexcept
{
    usb::generic::xhci::XhciTrb nopCmd {};
    nopCmd.control = 23U << 10U;
    usb::generic::xhci::XhciTrb slotCmd {};
    slotCmd.control = 9U << 10U;
    if ((xhci.enqueueCommand(nopCmd) != usb::generic::xhci::XhciStatus::Ok)
        || (xhci.enqueueCommand(slotCmd) != usb::generic::xhci::XhciStatus::Ok)) {
        return false;
    }
    uint32_t okCount = 0U;
    bool gotSlot     = false;
    for (uint32_t iter = 0U; (iter < 200000U) && (okCount < 2U); ++iter) {
        usb::generic::xhci::XhciTrb evt {};
        if (xhci.pollEvent(evt) != usb::generic::xhci::XhciStatus::Ok)
            continue;
        const uint32_t type = (evt.control >> 10U) & 0x3FU;
        const uint32_t code = (evt.status >> 24U) & 0xFFU;
        if ((type == usb::generic::xhci::kTrbTypeCmdCompletion) && (code == 1U)) {
            ++okCount;
            if (((evt.control >> 24U) & 0xFFU) != 0U)
                gotSlot = true;
        }
    }
    return (okCount == 2U) && gotSlot;
}

/// @brief Initialise generic `xHCI`, verify port presence, and run live command ring checks.
/// @param info Read-only platform device metadata snapshot.
/// @satisfies VICTORIOS-SRV-DRV-001-09
static void initPlatformXhci(const victorios::ipc::PlatformDeviceInfo& info) noexcept
{
    if ((info.presentMask & 0x02U) == 0U)
        return;
    constexpr uint64_t kMmioAddr = 0x0000700000510000ULL;
    constexpr uint64_t kDmaAddr  = 0x0000700000520000ULL;
    const int64_t dmaPhysRaw     = victorios::user::sysQueryFramePhys(11U);
    if ((dmaPhysRaw <= 0LL) || (victorios::user::sysMapFrame(10U, kMmioAddr, true) != 0LL)
        || (victorios::user::sysMapFrame(11U, kDmaAddr, true) != 0LL)) {
        return;
    }
    uint8_t* dmaVirt          = __builtin_bit_cast(uint8_t*, static_cast<uintptr_t>(kDmaAddr));
    const uint64_t dmaPhys    = static_cast<uint64_t>(dmaPhysRaw);
    const uintptr_t mmioBase  = static_cast<uintptr_t>(kMmioAddr);
    const uint32_t hcs2       = victorios::hal::VolatileMmio::read32(mmioBase, usb::generic::xhci::kCapRegHcsParams2);
    const uint16_t spRequired = usb::generic::xhci::decodeMaxScratchpadBuffers(hcs2);
    usb::generic::xhci::XhciScratchpadPool sp {};
    if (spRequired > 0U) {
        sp.arrayVirt = dmaVirt + 0x1000U;
        sp.arrayPhys = dmaPhys + 0x1000ULL;
        sp.pagesVirt = dmaVirt + 0x2000U;
        sp.pagesPhys = dmaPhys + 0x2000ULL;
        sp.pageCount
            = static_cast<uint16_t>((info.xhciDmaBytes > 0x2000U) ? ((info.xhciDmaBytes - 0x2000U) / 4096U) : 0U);
    }
    usb::generic::xhci::XhciDriver<victorios::hal::VolatileMmio, 4096U> xhci;
    if (xhci.initialize(mmioBase, dmaVirt, dmaPhys, sp) != usb::generic::xhci::XhciStatus::Ok)
        return;
    const bool cmdOk = (xhci.maxPorts() > 0U) && verifyXhciCommands(xhci);
    (void)xhci.shutdown();
    if (cmdOk) {
        static const char kOk[] = "[VICTORIOS] Drv xhci: OK\n";
        (void)victorios::user::sysWriteDebug(kOk, sizeof(kOk) - 1U);
    }
}

/// @brief Issue a three-stage `GET_DESCRIPTOR` device control transfer over `EHCI`.
/// @param ehci Initialised `EHCI` controller instance.
/// @param dmaVirt Mapped `DMA` pool virtual address.
/// @param dmaPhys Physical base address of `dmaVirt`.
/// @return True when the attached device returned a valid 18-byte device descriptor.
/// @satisfies VICTORIOS-SRV-DRV-001-09
static bool runEhciGetDescriptor(usb::generic::ehci::EhciDriver<victorios::hal::VolatileMmio, 20000000U>& ehci,
    uint8_t* dmaVirt, uint64_t dmaPhys) noexcept
{
    for (size_t i = 0U; i < 64U; ++i)
        dmaVirt[0x2000U + i] = 0U;
    dmaVirt[0x2000U]                    = 0x80U;
    dmaVirt[0x2001U]                    = 0x06U;
    dmaVirt[0x2003U]                    = 0x01U;
    dmaVirt[0x2006U]                    = 18U;
    const volatile uint8_t* const inBuf = dmaVirt + 0x2040U;
    const usb::generic::ehci::EhciEndpointConfig ep {
        .deviceAddr        = 0U,
        .endpointNum       = 0U,
        .speed             = 2U,
        .maxPacketSize     = 64U,
        .dataToggleControl = true,
        .controlEndpoint   = false,
        .hubAddr           = 0U,
        .hubPort           = 0U,
        .mult              = 1U,
    };
    const uint32_t setupTok = (8U << 16U) | (3U << 10U) | (2U << 8U);
    const uint32_t dataTok  = (1U << 31U) | (18U << 16U) | (3U << 10U) | (1U << 8U);
    const uint32_t statTok  = (1U << 31U) | (3U << 10U) | (0U << 8U);
    if (ehci.submitAsyncQtd(ep, setupTok, dmaPhys + 0x2000ULL) != usb::generic::ehci::EhciStatus::Ok)
        return false;
    if (ehci.submitAsyncQtd(ep, dataTok, dmaPhys + 0x2040ULL) != usb::generic::ehci::EhciStatus::Ok)
        return false;
    if (ehci.submitAsyncQtd(ep, statTok, dmaPhys + 0x2080ULL) != usb::generic::ehci::EhciStatus::Ok)
        return false;
    return (inBuf[0] == 18U) && (inBuf[1] == 1U);
}

/// @brief Reset the first connected `EHCI` root port and wait until it is enabled.
/// @param ehci Initialised `EHCI` controller instance.
/// @param mmioBase Mapped virtual base address of `BAR0`.
/// @param opBase Operational register base offset.
/// @return True when a connected port completed reset and entered the enabled state.
/// @satisfies VICTORIOS-SRV-DRV-001-09
static bool resetAndEnableEhciPort(const usb::generic::ehci::EhciDriver<victorios::hal::VolatileMmio, 20000000U>& ehci,
    uintptr_t mmioBase, uint32_t opBase) noexcept
{
    for (uint8_t p = 0U; p < ehci.portCount(); ++p) {
        const uint32_t off = opBase + usb::generic::ehci::kOpRegPortBase + (static_cast<uint32_t>(p) * 4U);
        if ((victorios::hal::VolatileMmio::read32(mmioBase, off) & 1U) == 0U)
            continue;
        if (ehci.resetRootPort(p) != usb::generic::ehci::EhciStatus::Ok)
            return false;
        for (uint32_t s = 0U; s < 50000U; ++s)
            asm volatile("pause");
        const uint32_t rst = victorios::hal::VolatileMmio::read32(mmioBase, off);
        victorios::hal::VolatileMmio::write32(
            mmioBase, off, usb::generic::ehci::sanitiseEhciPortsc(rst) & ~usb::generic::ehci::kPortscReset);
        for (uint32_t w = 0U; w < 50000U; ++w) {
            const uint32_t st = victorios::hal::VolatileMmio::read32(mmioBase, off);
            if (((st & usb::generic::ehci::kPortscReset) == 0U) && ((st & 4U) != 0U))
                return true;
        }
        return false;
    }
    return false;
}

/// @brief Initialise generic `EHCI`, reset a connected port, and fetch its device descriptor.
/// @param info Read-only platform device metadata snapshot.
/// @satisfies VICTORIOS-SRV-DRV-001-09
static void initPlatformEhci(const victorios::ipc::PlatformDeviceInfo& info) noexcept
{
    if ((info.presentMask & 0x04U) == 0U)
        return;
    constexpr uint64_t kMmioAddr = 0x0000700000580000ULL;
    constexpr uint64_t kDmaAddr  = 0x0000700000590000ULL;
    const int64_t dmaPhysRaw     = victorios::user::sysQueryFramePhys(13U);
    if ((dmaPhysRaw <= 0LL) || (victorios::user::sysMapFrame(12U, kMmioAddr, true) != 0LL)
        || (victorios::user::sysMapFrame(13U, kDmaAddr, true) != 0LL)) {
        return;
    }
    const uintptr_t mmioBase = static_cast<uintptr_t>(kMmioAddr) + static_cast<uintptr_t>(info.ehciBarOffset);
    uint8_t* dmaVirt         = __builtin_bit_cast(uint8_t*, static_cast<uintptr_t>(kDmaAddr));
    const uint64_t dmaPhys   = static_cast<uint64_t>(dmaPhysRaw);
    usb::generic::ehci::EhciDriver<victorios::hal::VolatileMmio, 20000000U> ehci;
    if (ehci.initialize(mmioBase, dmaVirt, dmaPhys) != usb::generic::ehci::EhciStatus::Ok)
        return;
    const uint32_t opBase
        = victorios::hal::VolatileMmio::read32(mmioBase, usb::generic::ehci::kCapRegCapLength) & 0xFFU;
    const bool ok = resetAndEnableEhciPort(ehci, mmioBase, opBase) && runEhciGetDescriptor(ehci, dmaVirt, dmaPhys);
    victorios::hal::VolatileMmio::write32(mmioBase, opBase + usb::generic::ehci::kOpRegUsbCmd, 0U);
    if (ok) {
        static const char kOk[] = "[VICTORIOS] Drv ehci: OK\n";
        (void)victorios::user::sysWriteDebug(kOk, sizeof(kOk) - 1U);
    }
}

/// @brief Return the index of the first present `HDA` codec bit, or `15` when none are set.
/// @param codecMask Fifteen-bit `STATESTS` codec presence mask.
/// @return First active codec index in `[0..14]`, or `15` when absent.
/// @satisfies VICTORIOS-SRV-DRV-001-09
static uint8_t findFirstHdaCodec(uint16_t codecMask) noexcept
{
    const uint32_t mask = static_cast<uint32_t>(codecMask);
    for (uint32_t c = 0U; c < 15U; ++c) {
        if ((mask & (1U << c)) != 0U)
            return static_cast<uint8_t>(c);
    }
    return 15U;
}

/// @brief Initialise generic `HDA`, query codec vendor ID over `CORB`/`RIRB`, and configure a `BDL` stream.
/// @param info Read-only platform device metadata snapshot.
/// @satisfies VICTORIOS-SRV-DRV-001-09
static void initPlatformHda(const victorios::ipc::PlatformDeviceInfo& info) noexcept
{
    if ((info.presentMask & 0x08U) == 0U)
        return;
    constexpr uint64_t kMmioAddr = 0x00007000005A0000ULL;
    constexpr uint64_t kDmaAddr  = 0x00007000005B0000ULL;
    const int64_t dmaPhysRaw     = victorios::user::sysQueryFramePhys(15U);
    if ((dmaPhysRaw <= 0LL) || (victorios::user::sysMapFrame(14U, kMmioAddr, true) != 0LL)
        || (victorios::user::sysMapFrame(15U, kDmaAddr, true) != 0LL)) {
        return;
    }
    uint8_t* dmaVirt       = __builtin_bit_cast(uint8_t*, static_cast<uintptr_t>(kDmaAddr));
    const uint64_t dmaPhys = static_cast<uint64_t>(dmaPhysRaw);
    audio::generic::hda::HdaDriver<Ring3HdaMmio, 4096U> hda;
    if (hda.initialize(static_cast<uintptr_t>(kMmioAddr), dmaVirt, dmaPhys) != audio::generic::hda::HdaStatus::Ok)
        return;
    const uint8_t codec = findFirstHdaCodec(hda.codecMask());
    uint64_t resp       = 0ULL;
    uint16_t fmt        = 0U;
    if ((codec >= 15U) || (hda.sendVerb(codec, 0U, 0x000F0000U, resp) != audio::generic::hda::HdaStatus::Ok)
        || ((resp & 0xFFFFFFFFULL) == 0ULL) || !audio::generic::hda::encodePcmFormat(48000U, 2U, 16U, fmt)) {
        return;
    }
    auto* bdl      = static_cast<audio::generic::hda::HdaBdlEntry*>(static_cast<void*>(dmaVirt + 0x1000U));
    bdl[0].address = dmaPhys + 0x2000ULL;
    bdl[0].length  = 4096U;
    bdl[0].ioc     = 0U;
    bdl[1].address = dmaPhys + 0x3000ULL;
    bdl[1].length  = 4096U;
    bdl[1].ioc     = 1U;
    if (hda.configureOutputStream(dmaPhys + 0x1000ULL, 8192U, 1U, fmt) != audio::generic::hda::HdaStatus::Ok)
        return;
    hda.setOutputStreamRunning(true);
    hda.setOutputStreamRunning(false);
    static const char kOk[] = "[VICTORIOS] Drv hda: OK\n";
    (void)victorios::user::sysWriteDebug(kOk, sizeof(kOk) - 1U);
}

/// @brief Probe and initialise optional `SMBus`, `xHCI`, `EHCI`, and `HDA` platform drivers.
/// @satisfies VICTORIOS-SRV-DRV-001-09
void initOptionalPlatformDevices() noexcept
{
    constexpr uint64_t kInfoAddr = 0x0000700000500000ULL;
    if (victorios::user::sysMapFrame(17U, kInfoAddr, false) != 0LL)
        return;
    const victorios::ipc::PlatformDeviceInfo* const mapped
        = __builtin_bit_cast(const victorios::ipc::PlatformDeviceInfo*, static_cast<uintptr_t>(kInfoAddr));
    const victorios::ipc::PlatformDeviceInfo info = *mapped;
    initPlatformI801(info);
    initPlatformXhci(info);
    initPlatformEhci(info);
    initPlatformHda(info);
}
