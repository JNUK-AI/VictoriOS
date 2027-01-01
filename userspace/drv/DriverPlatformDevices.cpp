#include "DriverPlatformRuntime.hpp"

/// @brief Initialise Intel `I801`/`ICH9` `SMBus` and read one byte from an attached `SPD` `EEPROM`.
/// @param info Read-only platform device metadata snapshot.
/// @satisfies VICTORIOS-SRV-DRV-001-09
static void initPlatformI801(const victorios::ipc::PlatformDeviceInfo& info) noexcept
{
    if ((info.presentMask & 0x01U) == 0U)
        return;
    PlatformRuntimeState& rt = platformRuntime();
    if (!rt.smbus.initialize(info.i801IoBase, info.i801SpdWriteDisabled != 0U))
        return;
    bool spdOk = false;
    for (uint8_t addr = 0x50U; addr <= 0x57U; ++addr) {
        uint8_t val = 0U;
        if (rt.smbus.readByteData(addr, 0U, val) == smbus::intel::i801::SmbusStatus::Ok) {
            spdOk = true;
            break;
        }
    }
    if (spdOk) {
        static const char kOk[] = "[VICTORIOS] Drv i801_smbus: OK\n";
        logDrvBootMarker(kOk, sizeof(kOk) - 1U);
    }
}

/// @brief Yield until at least `ticks` monotonic kernel timer ticks (`10 ms` each) elapse.
/// @param ticks Minimum elapsed timer ticks.
/// @satisfies VICTORIOS-SRV-DRV-001-12
static void waitDriverTicks(uint64_t ticks) noexcept
{
    const int64_t startRaw = victorios::user::sysGetTicks();
    if (startRaw < 0LL)
        return;
    const uint64_t start = static_cast<uint64_t>(startRaw);
    for (uint32_t iter = 0U; iter < 5000000U; ++iter) {
        const int64_t nowRaw = victorios::user::sysGetTicks();
        if ((nowRaw >= 0LL) && (static_cast<uint64_t>(nowRaw) >= (start + ticks)))
            return;
        // misra-cpp23-exempt: MISRA-M23-039 (best-effort-cleanup) - best-effort yield while polling
        (void)victorios::user::sysYield();
    }
}

/// @brief Wait for No-Op and Enable Slot command completion events on `xHCI`.
/// @param xhci Initialised `xHCI` controller instance.
/// @return True when both commands succeeded and allocated a non-zero slot.
/// @satisfies VICTORIOS-SRV-DRV-001-09
static bool verifyXhciCommands(usb::generic::xhci::XhciDriver<victorios::hal::VolatileMmio, 200000U>& xhci) noexcept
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
        if (xhci.pollEvent(evt) != usb::generic::xhci::XhciStatus::Ok) {
            if ((iter & 0x3FFFU) == 0x3FFFU)
                waitDriverTicks(1U);
            continue;
        }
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

/// @brief Scan `xHCI` root-hub `PORTSC` registers for connected devices after bring-up.
/// @param mmioBase Mapped virtual base address of `xHCI` `BAR0`.
/// @param maxPorts Number of root-hub ports exposed by `HCSPARAMS1`.
/// @satisfies VICTORIOS-SRV-DRV-001-09
static void scanXhciRootPorts(uintptr_t mmioBase, uint8_t maxPorts) noexcept
{
    const uint32_t capLen = victorios::hal::VolatileMmio::read32(mmioBase, 0U) & 0xFFU;
    const uint8_t limit   = (maxPorts <= 16U) ? maxPorts : static_cast<uint8_t>(16U);
    for (uint8_t p = 0U; p < limit; ++p) {
        const uint32_t off = capLen + 0x400U + (static_cast<uint32_t>(p) * 0x10U);
        const uint32_t sts = victorios::hal::VolatileMmio::read32(mmioBase, off);
        if ((sts & 1U) != 0U)
            ++platformRuntime().usbHidEvents;
    }
}

/// @brief Initialise persistent `xHCI`, verify port presence, and keep command rings live.
/// @param info Read-only platform device metadata snapshot.
/// @satisfies VICTORIOS-SRV-DRV-001-09
static void initPlatformXhci(const victorios::ipc::PlatformDeviceInfo& info) noexcept
{
    if ((info.presentMask & 0x02U) == 0U)
        return;
    PlatformRuntimeState& rt = platformRuntime();
    const int64_t dmaPhysRaw = victorios::user::sysQueryFramePhys(victorios::ipc::kDrvCapXhciDma);
    if (dmaPhysRaw <= 0LL)
        return;
    if (!rt.framesMapped
        && ((victorios::user::sysMapFrame(victorios::ipc::kDrvCapXhciMmio, kDrvXhciMmioVirt, true) != 0LL)
            || (victorios::user::sysMapFrame(victorios::ipc::kDrvCapXhciDma, kDrvXhciDmaVirt, true) != 0LL))) {
        return;
    }
    uint8_t* dmaVirt          = __builtin_bit_cast(uint8_t*, static_cast<uintptr_t>(kDrvXhciDmaVirt));
    const uint64_t dmaPhys    = static_cast<uint64_t>(dmaPhysRaw);
    const uintptr_t mmioBase  = static_cast<uintptr_t>(kDrvXhciMmioVirt);
    const uint32_t hcs2       = victorios::hal::VolatileMmio::read32(mmioBase, usb::generic::xhci::kCapRegHcsParams2);
    const uint16_t spRequired = usb::generic::xhci::decodeMaxScratchpadBuffers(hcs2);
    usb::generic::xhci::XhciScratchpadPool sp {};
    if (spRequired > 0U) {
        sp.arrayVirt = dmaVirt + 0x1000U;
        sp.arrayPhys = dmaPhys + 0x1000ULL;
        sp.pagesVirt = dmaVirt + 0x2000U;
        sp.pagesPhys = dmaPhys + 0x2000ULL;
        sp.pageCount
            = static_cast<uint16_t>((info.xhciDmaBytes > 0x6000U) ? ((info.xhciDmaBytes - 0x6000U) / 4096U) : 0U);
    }
    if (rt.xhci.initialize(mmioBase, dmaVirt, dmaPhys, sp) != usb::generic::xhci::XhciStatus::Ok)
        return;
    const bool cmdOk = (rt.xhci.maxPorts() > 0U) && verifyXhciCommands(rt.xhci);
    if (!cmdOk) {
        if (rt.xhci.shutdown() != usb::generic::xhci::XhciStatus::Ok) {
            // Best-effort halt on failed xHCI bring-up.
        }
        return;
    }
    rt.xhciReady = true;
    scanXhciRootPorts(mmioBase, rt.xhci.maxPorts());
    static const char kOk[] = "[VICTORIOS] Drv xhci: OK\n";
    logDrvBootMarker(kOk, sizeof(kOk) - 1U);
    initXhciBootKeyboard(mmioBase, dmaVirt, dmaPhys, info.xhciDmaBytes);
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
    const victorios::hal::UsbSetupPacket setup = victorios::hal::makeGetDescriptorPacket(1U, 0U, 18U);
    __builtin_memcpy(dmaVirt + 0x2000U, &setup, sizeof(setup));
    const volatile uint8_t* const inBuf = dmaVirt + 0x2040U;
    const usb::generic::ehci::EhciEndpointConfig ep {
        0U,
        0U,
        2U,
        64U,
        true,
        false,
        0U,
        0U,
        1U,
    };
    const uint32_t setupTok = (8U << 16U) | (3U << 10U) | (2U << 8U);
    const uint32_t dataTok  = (1U << 31U) | (18U << 16U) | (3U << 10U) | (1U << 8U);
    const uint32_t statTok  = (1U << 31U) | (3U << 10U) | (0U << 8U);
    if ((ehci.submitAsyncQtd(ep, setupTok, dmaPhys + 0x2000ULL) != usb::generic::ehci::EhciStatus::Ok)
        || (ehci.submitAsyncQtd(ep, dataTok, dmaPhys + 0x2040ULL) != usb::generic::ehci::EhciStatus::Ok)
        || (ehci.submitAsyncQtd(ep, statTok, dmaPhys + 0x2080ULL) != usb::generic::ehci::EhciStatus::Ok)) {
        return false;
    }
    return (inBuf[0] == 18U) && (inBuf[1] == 1U);
}

/// @brief Issue a two-stage no-data `USB` control write (`SETUP` + `STATUS IN`) over `EHCI`.
/// @param ehci Initialised `EHCI` controller instance.
/// @param devAddr Target `USB` device address (`0` or `1`).
/// @param pkt Eight-byte setup packet payload.
/// @param dmaVirt Mapped `DMA` pool virtual address.
/// @param dmaPhys Physical base address of `dmaVirt`.
/// @return True when both control stages completed cleanly.
/// @satisfies VICTORIOS-SRV-DRV-001-24
static bool runEhciNoDataControl(usb::generic::ehci::EhciDriver<victorios::hal::VolatileMmio, 20000000U>& ehci,
    uint8_t devAddr, const victorios::hal::UsbSetupPacket& pkt, uint8_t* dmaVirt, uint64_t dmaPhys) noexcept
{
    __builtin_memcpy(dmaVirt + 0x2000U, &pkt, sizeof(pkt));
    const usb::generic::ehci::EhciEndpointConfig ep { devAddr, 0U, 2U, 64U, true, false, 0U, 0U, 1U };
    const uint32_t setupTok  = (8U << 16U) | (3U << 10U) | (2U << 8U);
    const uint32_t statInTok = (1U << 31U) | (3U << 10U) | (1U << 8U);
    return (ehci.submitAsyncQtd(ep, setupTok, dmaPhys + 0x2000ULL) == usb::generic::ehci::EhciStatus::Ok)
        && (ehci.submitAsyncQtd(ep, statInTok, dmaPhys + 0x2080ULL) == usb::generic::ehci::EhciStatus::Ok);
}

/// @brief Populate a periodic interrupt-`IN` `qTD` and link it to `qh`.
/// @param dmaVirt Mapped `DMA` pool virtual address.
/// @param dmaPhys Physical base address of `dmaVirt`.
/// @param repLen Interrupt report length in bytes.
/// @param bufs Five low 32-bit `qTD` buffer pointers.
/// @param exts Five upper 32-bit extended `qTD` buffer pointers.
/// @satisfies VICTORIOS-SRV-DRV-001-24
static void fillEhciPeriodicQtd(
    // misra-cpp23-exempt: MISRA-M23-020 (constexpr-cpp23) - mutates DMA descriptors via typed views
    uint8_t* dmaVirt, uint64_t dmaPhys, uint16_t repLen, const uint32_t (&bufs)[5], const uint32_t (&exts)[5]) noexcept
{
    auto* qtd = static_cast<volatile usb::generic::ehci::EhciQtd*>(static_cast<void*>(dmaVirt + 0x2280U));
    for (size_t i = 0U; i < usb::generic::ehci::kEhciMaxQtdPages; ++i) {
        qtd->buffer[i]    = bufs[i];
        qtd->extBuffer[i] = exts[i];
    }
    qtd->nextQtd    = 1U;
    qtd->altNextQtd = 1U;
    qtd->token      = (static_cast<uint32_t>(repLen) << 16U) | (1U << 15U) | (3U << 10U) | (1U << 8U)
        | usb::generic::ehci::kQtdTokenActive;
    auto* frameList       = static_cast<uint32_t*>(static_cast<void*>(dmaVirt));
    const uint32_t qhLink = static_cast<uint32_t>((dmaPhys + 0x2200ULL) & 0xFFFFFFE0ULL) | 0x2U;
    for (size_t f = 0U; f < 1024U; f += 8U)
        frameList[f] = qhLink;
}

/// @brief Arm a non-blocking periodic interrupt-`IN` `QH` and `qTD` for Boot-`HID` reports.
/// @param slotIdx Zero-based `EHCI` slot index (`0` or `1`).
/// @param dmaVirt Mapped `DMA` pool virtual address.
/// @param dmaPhys Physical base address of `dmaVirt`.
/// @satisfies VICTORIOS-SRV-DRV-001-24
static void armEhciPeriodicHid(size_t slotIdx, uint8_t* dmaVirt, uint64_t dmaPhys) noexcept
{
    PlatformRuntimeState& rt                     = platformRuntime();
    const bool isKbd                             = (rt.bootKbdEp[slotIdx].valid != 0U);
    const victorios::hal::UsbBootHidEndpoint& ep = isKbd ? rt.bootKbdEp[slotIdx] : rt.bootMouseEp[slotIdx];
    const uint16_t rawMps                        = ep.maxPacketSize;
    const uint16_t mps
        = (rawMps == 0U) ? static_cast<uint16_t>(8U) : ((rawMps <= 64U) ? rawMps : static_cast<uint16_t>(64U));
    const uint16_t clamped = (mps < 3U) ? static_cast<uint16_t>(3U) : ((mps > 8U) ? static_cast<uint16_t>(8U) : mps);
    const uint16_t repLen  = isKbd ? static_cast<uint16_t>(8U) : clamped;
    const usb::generic::ehci::EhciEndpointConfig intrCfg { 1U, static_cast<uint8_t>(ep.endpointAddr & 0x0FU), 2U, mps,
        true, false, 0U, 0U, 1U };
    uint32_t epChars = 0U;
    uint32_t epCaps  = 0U;
    uint32_t bufs[5] {};
    uint32_t exts[5] {};
    if (!usb::generic::ehci::encodeEhciQhEndpoint(intrCfg, false, epChars, epCaps)
        || !usb::generic::ehci::populateEhciQtdBuffers(dmaPhys + 0x2300ULL, repLen, true, bufs, exts)) {
        return;
    }
    for (size_t i = 0x2200U; i < 0x2340U; ++i)
        dmaVirt[i] = 0U;
    auto* qh       = static_cast<volatile usb::generic::ehci::EhciQh*>(static_cast<void*>(dmaVirt + 0x2200U));
    qh->horizLink  = 1U;
    qh->epChars    = epChars;
    qh->epCaps     = epCaps | 0x01U;
    qh->curQtd     = 0U;
    qh->altNextQtd = 1U;
    qh->token      = 0U;
    qh->nextQtd    = static_cast<uint32_t>((dmaPhys + 0x2280ULL) & 0xFFFFFFFFULL);
    fillEhciPeriodicQtd(dmaVirt, dmaPhys, repLen, bufs, exts);
    rt.ehciDmaVirt[slotIdx]   = dmaVirt;
    rt.ehciDmaPhys[slotIdx]   = dmaPhys;
    rt.ehciIntrLen[slotIdx]   = repLen;
    rt.ehciIntrIsKbd[slotIdx] = isKbd;
    rt.ehciIntrArmed[slotIdx] = true;
}

/// @brief Fetch a bounded `USB` configuration descriptor slice over `EHCI` `EP0`.
/// @param ehci Initialised `EHCI` controller instance.
/// @param dmaVirt Mapped `DMA` pool virtual address.
/// @param dmaPhys Physical base address of `dmaVirt`.
/// @param len Requested descriptor byte length (`1..128`).
/// @return True when all three control transfer stages completed cleanly.
/// @satisfies VICTORIOS-SRV-DRV-001-12
static bool fetchEhciConfigDesc(usb::generic::ehci::EhciDriver<victorios::hal::VolatileMmio, 20000000U>& ehci,
    uint8_t* dmaVirt, uint64_t dmaPhys, uint16_t len) noexcept
{
    const usb::generic::ehci::EhciEndpointConfig ep { 0U, 0U, 2U, 64U, true, false, 0U, 0U, 1U };
    const victorios::hal::UsbSetupPacket pkt = victorios::hal::makeGetDescriptorPacket(2U, 0U, len);
    __builtin_memcpy(dmaVirt + 0x2000U, &pkt, sizeof(pkt));
    const uint32_t setupTok = (8U << 16U) | (3U << 10U) | (2U << 8U);
    const uint32_t dataTok  = (1U << 31U) | (static_cast<uint32_t>(len) << 16U) | (3U << 10U) | (1U << 8U);
    const uint32_t statTok  = (1U << 31U) | (3U << 10U) | (0U << 8U);
    return (ehci.submitAsyncQtd(ep, setupTok, dmaPhys + 0x2000ULL) == usb::generic::ehci::EhciStatus::Ok)
        && (ehci.submitAsyncQtd(ep, dataTok, dmaPhys + 0x2040ULL) == usb::generic::ehci::EhciStatus::Ok)
        && (ehci.submitAsyncQtd(ep, statTok, dmaPhys + 0x2100ULL) == usb::generic::ehci::EhciStatus::Ok)
        && ((len != 9U) || ((dmaVirt[0x2040U] >= 9U) && (dmaVirt[0x2041U] == 2U)));
}

/// @brief Probe Boot-`HID` configuration descriptors on an attached `EHCI` device (best effort).
/// @param slotIdx Zero-based `EHCI` slot index (`0` or `1`).
/// @param ehci Initialised `EHCI` controller instance.
/// @param dmaVirt Mapped `DMA` pool virtual address.
/// @param dmaPhys Physical base address of `dmaVirt`.
/// @satisfies VICTORIOS-SRV-DRV-001-12
static void probeEhciBootHidConfig(size_t slotIdx,
    usb::generic::ehci::EhciDriver<victorios::hal::VolatileMmio, 20000000U>& ehci, uint8_t* dmaVirt,
    uint64_t dmaPhys) noexcept
{
    for (size_t i = 0U; i < 256U; ++i)
        dmaVirt[0x2000U + i] = 0U;
    if (!fetchEhciConfigDesc(ehci, dmaVirt, dmaPhys, 9U))
        return;
    const uint16_t rawLen = static_cast<uint16_t>(
        static_cast<uint32_t>(dmaVirt[0x2042U]) | (static_cast<uint32_t>(dmaVirt[0x2043U]) << 8U));
    const uint16_t totalLen
        = (rawLen >= 9U) ? ((rawLen <= 128U) ? rawLen : static_cast<uint16_t>(128U)) : static_cast<uint16_t>(9U);
    if (!fetchEhciConfigDesc(ehci, dmaVirt, dmaPhys, totalLen))
        return;
    PlatformRuntimeState& rt = platformRuntime();
    if (!victorios::hal::parseUsbBootHidConfig(victorios::types::Span<const uint8_t>(dmaVirt + 0x2040U, totalLen),
            rt.bootKbdEp[slotIdx], rt.bootMouseEp[slotIdx])) {
        return;
    }
    ++rt.usbHidEvents;
    if (!runEhciNoDataControl(ehci, 0U, victorios::hal::makeSetAddressPacket(1U), dmaVirt, dmaPhys))
        return;
    waitDriverTicks(1U);
    if (!runEhciNoDataControl(ehci, 1U, victorios::hal::makeSetConfigPacket(1U), dmaVirt, dmaPhys))
        return;
    uint8_t iface = rt.bootMouseEp[slotIdx].interfaceNum;
    if (rt.bootKbdEp[slotIdx].valid != 0U)
        iface = rt.bootKbdEp[slotIdx].interfaceNum;
    if (!runEhciNoDataControl(ehci, 1U, victorios::hal::makeHidSetProtocolPacket(iface, true), dmaVirt, dmaPhys)) {
        // Best-effort Boot protocol selection.
    }
    if (!runEhciNoDataControl(ehci, 1U, victorios::hal::makeHidSetIdlePacket(iface, 0U), dmaVirt, dmaPhys)) {
        // Best-effort idle report suppression.
    }
    armEhciPeriodicHid(slotIdx, dmaVirt, dmaPhys);
}

/// @brief Reset the first connected `EHCI` root port and wait until it is enabled.
/// @param ehci Initialised `EHCI` controller instance.
/// @param mmioBase Mapped virtual base address of `BAR0`.
/// @param opBase Operational register base offset.
/// @return True when a connected port completed reset and entered the enabled state.
/// @satisfies VICTORIOS-SRV-DRV-001-12
static bool resetAndEnableEhciPort(const usb::generic::ehci::EhciDriver<victorios::hal::VolatileMmio, 20000000U>& ehci,
    uintptr_t mmioBase, uint32_t opBase) noexcept
{
    for (uint8_t p = 0U; p < ehci.portCount(); ++p) {
        const uint32_t off = opBase + usb::generic::ehci::kOpRegPortBase + (static_cast<uint32_t>(p) * 4U);
        if ((victorios::hal::VolatileMmio::read32(mmioBase, off) & 1U) == 0U)
            continue;
        if (ehci.resetRootPort(p) != usb::generic::ehci::EhciStatus::Ok)
            return false;
        waitDriverTicks(6U);
        const uint32_t rst = victorios::hal::VolatileMmio::read32(mmioBase, off);
        victorios::hal::VolatileMmio::write32(
            mmioBase, off, usb::generic::ehci::sanitiseEhciPortsc(rst) & ~usb::generic::ehci::kPortscReset);
        for (uint32_t w = 0U; w < 200000U; ++w) {
            const uint32_t st = victorios::hal::VolatileMmio::read32(mmioBase, off);
            if (((st & usb::generic::ehci::kPortscReset) == 0U) && ((st & 4U) != 0U))
                return true;
            if ((w & 0x3FFFU) == 0x3FFFU)
                waitDriverTicks(1U);
        }
        return false;
    }
    return false;
}

/// @brief Initialise one persistent `EHCI` controller slot (`0` or `1`).
/// @param slotIdx Zero-based `EHCI` index (`0` or `1`).
/// @param mmioCap `MMIO` frame capability slot.
/// @param dmaCap `DMA` frame capability slot.
/// @param addrs Packed `{mmioVirt, dmaVirt, barOff}`.
/// @return True when the controller initialised and fetched a device descriptor.
/// @satisfies VICTORIOS-SRV-DRV-001-12
static bool initPlatformEhciSlot(size_t slotIdx, uint32_t mmioCap, uint32_t dmaCap, const uint64_t (&addrs)[3]) noexcept
{
    PlatformRuntimeState& rt = platformRuntime();
    const int64_t dmaPhysRaw = victorios::user::sysQueryFramePhys(dmaCap);
    if (dmaPhysRaw <= 0LL)
        return false;
    if (!rt.framesMapped
        && ((victorios::user::sysMapFrame(mmioCap, addrs[0], true) != 0LL)
            || (victorios::user::sysMapFrame(dmaCap, addrs[1], true) != 0LL))) {
        return false;
    }
    const uintptr_t mmioBase = static_cast<uintptr_t>(addrs[0] + addrs[2]);
    uint8_t* dmaVirt         = __builtin_bit_cast(uint8_t*, static_cast<uintptr_t>(addrs[1]));
    const uint64_t dmaPhys   = static_cast<uint64_t>(dmaPhysRaw);
    if (rt.ehci[slotIdx].initialize(mmioBase, dmaVirt, dmaPhys) != usb::generic::ehci::EhciStatus::Ok)
        return false;
    waitDriverTicks(2U);
    const uint32_t opBase
        = victorios::hal::VolatileMmio::read32(mmioBase, usb::generic::ehci::kCapRegCapLength) & 0xFFU;
    const bool ok = resetAndEnableEhciPort(rt.ehci[slotIdx], mmioBase, opBase)
        && runEhciGetDescriptor(rt.ehci[slotIdx], dmaVirt, dmaPhys);
    if (ok) {
        probeEhciBootHidConfig(slotIdx, rt.ehci[slotIdx], dmaVirt, dmaPhys);
        rt.ehciReady[slotIdx] = true;
    } else {
        victorios::hal::VolatileMmio::write32(mmioBase, opBase + usb::generic::ehci::kOpRegUsbCmd, 0U);
    }
    return ok;
}

/// @brief Initialise primary and optional secondary `EHCI` controllers.
/// @param info Read-only platform device metadata snapshot.
/// @satisfies VICTORIOS-SRV-DRV-001-09
static void initPlatformEhci(const victorios::ipc::PlatformDeviceInfo& info) noexcept
{
    bool anyOk = false;
    if ((info.presentMask & 0x04U) != 0U) {
        const uint64_t addrs[3] { kDrvEhci0MmioVirt, kDrvEhci0DmaVirt, info.ehciBarOffset };
        anyOk = initPlatformEhciSlot(0U, victorios::ipc::kDrvCapEhci0Mmio, victorios::ipc::kDrvCapEhci0Dma, addrs);
    }
    if ((info.presentMask & 0x40U) != 0U) {
        const uint64_t addrs[3] { kDrvEhci1MmioVirt, kDrvEhci1DmaVirt, info.ehci1BarOffset };
        if (initPlatformEhciSlot(1U, victorios::ipc::kDrvCapEhci1Mmio, victorios::ipc::kDrvCapEhci1Dma, addrs))
            anyOk = true;
    }
    if (anyOk) {
        static const char kOk[] = "[VICTORIOS] Drv ehci: OK\n";
        logDrvBootMarker(kOk, sizeof(kOk) - 1U);
    }
}

/// @brief Return the index of the first present `HDA` codec bit, or `15` when none are set.
/// @param codecMask Fifteen-bit `STATESTS` codec presence mask.
/// @return First active codec index in `[0..14]`, or `15` when absent.
/// @satisfies VICTORIOS-SRV-DRV-001-12
static uint8_t findFirstHdaCodec(uint16_t codecMask) noexcept
{
    const uint32_t mask = static_cast<uint32_t>(codecMask);
    for (uint32_t c = 0U; c < 15U; ++c) {
        if ((mask & (1U << c)) != 0U)
            return static_cast<uint8_t>(c);
    }
    return 15U;
}

/// @brief Discover an active `HDA` codec address via `STATESTS` or direct verb probing after soft-reset.
/// @param hda Initialised `HdaDriver` instance.
/// @param base Mapped virtual base address of `HDA` `BAR0`.
/// @return Responsive codec address in `[0..14]`, or `15` when none responded.
/// @satisfies VICTORIOS-SRV-DRV-001-12
static uint8_t discoverLiveHdaCodec(audio::generic::hda::HdaDriver<Ring3HdaMmio, 200000U>& hda, uintptr_t base) noexcept
{
    const uint16_t settledMask = static_cast<uint16_t>(
        hda.codecMask() | (Ring3HdaMmio::read16(base, audio::generic::hda::kRegStateSts) & 0x7FFFU));
    const uint8_t masked = findFirstHdaCodec(settledMask);
    uint64_t resp        = 0ULL;
    if ((masked < 15U) && (hda.sendVerb(masked, 0U, 0x000F0000U, resp) == audio::generic::hda::HdaStatus::Ok)
        && ((resp & 0xFFFFFFFFULL) != 0ULL)) {
        return masked;
    }
    // QEMU ich9-intel-hda clears STATESTS across GCTL.CRST soft-reset on failover.
    for (uint8_t cand = 0U; cand < 4U; ++cand) {
        resp = 0ULL;
        if ((hda.sendVerb(cand, 0U, 0x000F0000U, resp) == audio::generic::hda::HdaStatus::Ok)
            && ((resp & 0xFFFFFFFFULL) != 0ULL)) {
            return cand;
        }
    }
    return 15U;
}

/// @brief Initialise persistent `HDA` and `HdaPcmEngine` over the `16 kB` `DMA` pool.
/// @param info Read-only platform device metadata snapshot.
/// @satisfies VICTORIOS-SRV-DRV-001-12
static void initPlatformHda(const victorios::ipc::PlatformDeviceInfo& info) noexcept
{
    if ((info.presentMask & 0x08U) == 0U)
        return;
    PlatformRuntimeState& rt = platformRuntime();
    const int64_t dmaPhysRaw = victorios::user::sysQueryFramePhys(victorios::ipc::kDrvCapHdaDma);
    if (dmaPhysRaw <= 0LL)
        return;
    if (!rt.framesMapped
        && ((victorios::user::sysMapFrame(victorios::ipc::kDrvCapHdaMmio, kDrvHdaMmioVirt, true) != 0LL)
            || (victorios::user::sysMapFrame(victorios::ipc::kDrvCapHdaDma, kDrvHdaDmaVirt, true) != 0LL))) {
        return;
    }
    uint8_t* dmaVirt       = __builtin_bit_cast(uint8_t*, static_cast<uintptr_t>(kDrvHdaDmaVirt));
    const uint64_t dmaPhys = static_cast<uint64_t>(dmaPhysRaw);
    const uintptr_t base   = static_cast<uintptr_t>(kDrvHdaMmioVirt);
    // Quiesce prior rings/output stream cleanly when re-initialising after failover.
    const uint32_t gcap      = static_cast<uint32_t>(Ring3HdaMmio::read16(base, audio::generic::hda::kRegGcap));
    const uint32_t inStreams = (gcap >> 8U) & 0x0FU;
    const uint32_t outOff    = audio::generic::hda::kRegStreamBase + (inStreams * audio::generic::hda::kStreamStride);
    Ring3HdaMmio::write8(base, audio::generic::hda::kRegRirbSts, audio::generic::hda::kRirbStsClearMask);
    Ring3HdaMmio::write8(base, audio::generic::hda::kRegCorbCtl, 0U);
    Ring3HdaMmio::write8(base, audio::generic::hda::kRegRirbCtl, 0U);
    Ring3HdaMmio::write32(base, audio::generic::hda::kRegIntCtl, 0U);
    Ring3HdaMmio::write32(base, outOff, 0U);
    if (rt.hda.initialize(base, dmaVirt, dmaPhys) != audio::generic::hda::HdaStatus::Ok)
        return;
    waitDriverTicks(4U);
    const uint8_t codec = discoverLiveHdaCodec(rt.hda, base);
    if (codec >= 15U)
        return;
    if (rt.hdaPcm.configureDefaultOutputPath(rt.hda, base, dmaVirt, dmaPhys, codec)
        != audio::generic::hda::HdaStatus::Ok) {
        return;
    }
    rt.hdaMmioBase = base;
    rt.hda.setOutputStreamRunning(true);
    static const char kOk[] = "[VICTORIOS] Drv hda: OK\n";
    logDrvBootMarker(kOk, sizeof(kOk) - 1U);
}

/// @brief Read a bounded 256-byte `PROM` header slice and attempt `BIT` `VBIOS` parsing.
/// @param drv Initialised `GK107GL` driver instance.
/// @param mmioBase Mapped virtual base address of `BAR0`.
/// @satisfies VICTORIOS-SRV-DRV-001-11
static void tryLoadGk107glPromVbios(
    gpu::nvidia::gk107gl::Gk107glDriver<victorios::hal::VolatileMmio, 200000U>& drv, uintptr_t mmioBase) noexcept
{
    uint8_t promBuf[256U] {};
    for (size_t off = 0U; off < sizeof(promBuf); off += 4U) {
        const uint32_t word = victorios::hal::VolatileMmio::read32(mmioBase, static_cast<uint32_t>(0x300000U + off));
        promBuf[off]        = static_cast<uint8_t>(word & 0xFFU);
        promBuf[off + 1U]   = static_cast<uint8_t>((word >> 8U) & 0xFFU);
        promBuf[off + 2U]   = static_cast<uint8_t>((word >> 16U) & 0xFFU);
        promBuf[off + 3U]   = static_cast<uint8_t>((word >> 24U) & 0xFFU);
    }
    if (drv.loadVbios(victorios::types::Span<const uint8_t>(promBuf, sizeof(promBuf)))
        != gpu::nvidia::gk107gl::Gk107glStatus::Ok) {
        // Optional PROM image may be absent or shadowed.
    }
}

/// @brief Format one 32-bit value as 8 uppercase hexadecimal characters into `dst`.
/// @param dst Output character buffer with at least `pos + 8` bytes.
/// @param pos Starting write index inside `dst`.
/// @param val Value to encode in hexadecimal.
/// @satisfies VICTORIOS-SRV-DRV-001-11
static void appendHex32(char* dst, size_t pos, uint32_t val) noexcept
{
    static constexpr char kHex[] = "0123456789ABCDEF";
    for (size_t i = 0U; i < 8U; ++i) {
        const uint32_t shift = static_cast<uint32_t>((7U - i) * 4U);
        dst[pos + i]         = kHex[(val >> shift) & 0xFU];
    }
}

/// @brief Emit one diagnostic line reporting `GK107GL` silicon ID, temperature, and Stage-2 `PFIFO` state.
/// @param mmioBase Mapped virtual base address of `BAR0`.
/// @param idx Zero-based board `GPU` index `[0..3]`.
/// @param tempC Die temperature read from `NV_PTHERM_TEMP`.
/// @param fifoStatus Numeric `Gk107glStatus` returned by `bindHardwareFifoChannel()`.
/// @satisfies VICTORIOS-SRV-DRV-001-11
static void logGk107glDiag(uintptr_t mmioBase, size_t idx, uint32_t tempC, uint8_t fifoStatus) noexcept
{
    static const char kTmpl[] = "[VICTORIOS] Drv gk107gl[0]: boot0=0x00000000 temp=000C fifo=0 mmu=0x00000000 "
                                "rl=0x00000000\n";
    char buf[sizeof(kTmpl)] {};
    for (size_t i = 0U; i < sizeof(kTmpl); ++i)
        buf[i] = kTmpl[i];
    using Mmio           = victorios::hal::VolatileMmio;
    const uint32_t boot0 = Mmio::read32(mmioBase, gpu::nvidia::gk107gl::kRegPmcBoot0);
    const uint32_t mmu   = Mmio::read32(mmioBase, gpu::nvidia::gk107gl::kRegMmuInvalidate);
    const uint32_t rl    = Mmio::read32(mmioBase, gpu::nvidia::gk107gl::kRegPfifoEngRunlistBase);
    const uint32_t temp  = (tempC <= 999U) ? tempC : 999U;
    buf[24]              = static_cast<char>('0' + static_cast<char>(idx & 0x3U));
    appendHex32(buf, 36U, boot0);
    buf[50] = static_cast<char>('0' + static_cast<char>((temp / 100U) % 10U));
    buf[51] = static_cast<char>('0' + static_cast<char>((temp / 10U) % 10U));
    buf[52] = static_cast<char>('0' + static_cast<char>(temp % 10U));
    buf[60] = static_cast<char>('0' + static_cast<char>(fifoStatus % 10U));
    appendHex32(buf, 68U, mmu);
    appendHex32(buf, 82U, rl);
    logDrvBootMarker(buf, sizeof(kTmpl) - 1U);
}

/// @brief Bind Stage-2 `RAMIN`/`PDE`/`PFIFO` runlist and `DMA` rings for one `GK107GL` `GPU`.
/// @param drv Initialised `GK107GL` driver instance.
/// @param dmaVirt Mapped virtual base address of the `DMA` pool.
/// @param dmaPhys Physical base address of `dmaVirt`.
/// @return Typed status returned by `bindHardwareFifoChannel()`.
/// @satisfies VICTORIOS-SRV-DRV-001-11
static gpu::nvidia::gk107gl::Gk107glStatus bindGk107glStage2Fifo(
    gpu::nvidia::gk107gl::Gk107glDriver<victorios::hal::VolatileMmio, 200000U>& drv, uintptr_t dmaVirt,
    uint64_t dmaPhys) noexcept
{
    uint8_t* const dmaPtr = __builtin_bit_cast(uint8_t*, dmaVirt);
    gpu::nvidia::gk107gl::KeplerChannelSetupSpec spec {};
    spec.channelId       = 0U;
    spec.engineId        = 0U;
    spec.userdTarget     = gpu::nvidia::gk107gl::KeplerMemTarget::SysmemCoherent;
    spec.raminVramPhys   = 0x00800000ULL;
    spec.pdbVramPhys     = 0x00801000ULL;
    spec.ptVramPhys      = 0x00802000ULL;
    spec.runlistVramPhys = 0x00803000ULL;
    spec.userdPhys       = dmaPhys;
    spec.gpfifoGpuVa     = dmaPhys + 0x1000ULL;

    using GpFifo = gpu::nvidia::gk107gl::GpFifoEntry;
    gpu::nvidia::gk107gl::ChannelRingBacking backing {};
    backing.gpfifoVirt    = static_cast<volatile GpFifo*>(static_cast<void*>(dmaPtr + 0x1000U));
    backing.gpfifoGpuAddr = dmaPhys + 0x1000ULL;
    backing.pushVirt      = static_cast<volatile uint32_t*>(static_cast<void*>(dmaPtr + 0x2000U));
    backing.pushGpuAddr   = dmaPhys + 0x2000ULL;
    backing.fenceVirt     = static_cast<volatile uint64_t*>(static_cast<void*>(dmaPtr + 0x3000U));
    backing.fenceGpuAddr  = dmaPhys + 0x3000ULL;
    backing.userdVirt     = dmaVirt;

    const gpu::nvidia::gk107gl::Gk107glStatus st = drv.bindHardwareFifoChannel(spec, backing);
    if (st == gpu::nvidia::gk107gl::Gk107glStatus::Ok) {
        static const char kFifoOk[] = "[VICTORIOS] Drv gk107gl fifo: OK\n";
        logDrvBootMarker(kFifoOk, sizeof(kFifoOk) - 1U);
    }
    return st;
}

/// @brief Initialise one persistent `NVIDIA` `GK107GL` `GPU` and configure its Stage-2 `PFIFO` channel.
/// @param slot Read-only `PCI` and `BAR` aperture descriptor for this `GPU`.
/// @param idx Zero-based board `GPU` index `[0..3]`.
/// @satisfies VICTORIOS-SRV-DRV-001-11
static void initSingleGk107gl(const victorios::ipc::Gk107glPlatformSlot& slot, size_t idx) noexcept
{
    PlatformRuntimeState& rt  = platformRuntime();
    const uint32_t mmioCap    = static_cast<uint32_t>(victorios::ipc::kDrvCapGk107glBase + (idx * 2U));
    const uint32_t dmaCap     = mmioCap + 1U;
    const uint64_t mmioVirt   = 0x0000700008000000ULL + (static_cast<uint64_t>(idx) * 0x01200000ULL);
    const uint64_t dmaVirt    = mmioVirt + 0x01000000ULL;
    const int64_t mmioPhysRaw = victorios::user::sysQueryFramePhys(mmioCap);
    const int64_t dmaPhysRaw  = victorios::user::sysQueryFramePhys(dmaCap);
    if ((mmioPhysRaw <= 0LL) || (dmaPhysRaw <= 0LL))
        return;
    if (!rt.framesMapped
        && ((victorios::user::sysMapFrame(mmioCap, mmioVirt, true) != 0LL)
            || (victorios::user::sysMapFrame(dmaCap, dmaVirt, true) != 0LL))) {
        return;
    }
    gpu::nvidia::gk107gl::Gk107glDeviceInfo info {};
    info.bus            = slot.bus;
    info.device         = slot.device;
    info.function       = slot.function;
    info.irqLine        = slot.irqLine;
    info.vendorId       = gpu::nvidia::gk107gl::kNvidiaVendorId;
    info.deviceId       = slot.deviceId;
    info.subsysVendorId = gpu::nvidia::gk107gl::kNvidiaVendorId;
    info.subsysDeviceId = slot.subsysDeviceId;
    info.bar0MmioPhys   = static_cast<uint64_t>(mmioPhysRaw);
    info.bar1VramPhys   = slot.bar1VramPhys;
    info.bar3InstPhys   = slot.bar3InstPhys;

    gpu::nvidia::gk107gl::Gk107glDriver<victorios::hal::VolatileMmio, 200000U>& drv = rt.gk107gl[idx];
    const uintptr_t mmioBase                                                        = static_cast<uintptr_t>(mmioVirt);
    if (drv.initialize(mmioBase, info, 0x00800000ULL, 0x00200000ULL) != gpu::nvidia::gk107gl::Gk107glStatus::Ok)
        return;
    uint32_t tempC = 0U;
    if (drv.readDieTemperatureCelsius(tempC) != gpu::nvidia::gk107gl::Gk107glStatus::Ok)
        tempC = 0U;
    tryLoadGk107glPromVbios(drv, mmioBase);
    static const char kOk[] = "[VICTORIOS] Drv gk107gl: OK\n";
    logDrvBootMarker(kOk, sizeof(kOk) - 1U);
    const gpu::nvidia::gk107gl::Gk107glStatus fifoSt
        = bindGk107glStage2Fifo(drv, static_cast<uintptr_t>(dmaVirt), static_cast<uint64_t>(dmaPhysRaw));
    rt.gk107glReady[idx] = (fifoSt == gpu::nvidia::gk107gl::Gk107glStatus::Ok);
    logGk107glDiag(mmioBase, idx, tempC, static_cast<uint8_t>(fifoSt));
}

/// @brief Initialise every discovered `NVIDIA` `GK107GL` `GPU` exposed via capability slots `18..25`.
/// @param info Read-only platform device metadata snapshot.
/// @satisfies VICTORIOS-SRV-DRV-001-11
static void initPlatformGk107gl(const victorios::ipc::PlatformDeviceInfo& info) noexcept
{
    if ((info.presentMask & 0x10U) == 0U)
        return;
    const size_t count = (info.gk107glCount <= 4U) ? static_cast<size_t>(info.gk107glCount) : 4U;
    for (size_t idx = 0U; idx < count; ++idx)
        initSingleGk107gl(info.gk107gl[idx], idx);
}

/// @brief Emit one diagnostic line reporting Ellesmere initialisation and `SRBM_STATUS`.
/// @param srbm Raw 32-bit `SRBM_STATUS` register value read from `BAR5`.
/// @satisfies VICTORIOS-SRV-DRV-001-13
static void logEllesmereReady(uint32_t srbm) noexcept
{
    static const char kTmpl[] = "[VICTORIOS] Drv ellesmere: OK srbm=0x00000000\n";
    char buf[sizeof(kTmpl)] {};
    for (size_t i = 0U; i < sizeof(kTmpl); ++i)
        buf[i] = kTmpl[i];
    appendHex32(buf, 37U, srbm);
    logDrvBootMarker(buf, sizeof(kTmpl) - 1U);
}

/// @brief Configure the `AMD` Ellesmere `MEC` compute queue backing over mapped `DMA` memory.
/// @param rt Persistent platform runtime state holding the Ellesmere driver.
/// @param bar2Virt Mapped virtual base address of `BAR2` doorbell aperture.
/// @param dmaVirt Mapped virtual base address of the `DMA` ring pool.
/// @param dmaPhys Physical base address of `dmaVirt`.
/// @satisfies VICTORIOS-SRV-DRV-001-13
static void configureEllesmereMec(
    PlatformRuntimeState& rt, uint64_t bar2Virt, uintptr_t dmaVirt, uint64_t dmaPhys) noexcept
{
    uint8_t* const dmaPtr = __builtin_bit_cast(uint8_t*, dmaVirt);
    gpu::amd::ellesmere::MecQueueBacking backing {};
    backing.ringVirt     = static_cast<volatile uint32_t*>(static_cast<void*>(dmaPtr));
    backing.ringGpuAddr  = dmaPhys;
    backing.fenceVirt    = static_cast<volatile uint64_t*>(static_cast<void*>(dmaPtr + 0x1000U));
    backing.fenceGpuAddr = dmaPhys + 0x1000ULL;
    backing.doorbellVirt = static_cast<uintptr_t>(bar2Virt);
    if (rt.ellesmere.configureMecQueue(backing) == gpu::amd::ellesmere::EllesmereStatus::Ok) {
        rt.ellesmereReady          = true;
        static const char kMecOk[] = "[VICTORIOS] Drv ellesmere mec: OK\n";
        logDrvBootMarker(kMecOk, sizeof(kMecOk) - 1U);
    }
}

/// @brief Initialise persistent `AMD` Ellesmere `GPU` and configure its `MEC` queue via slots `26..28`.
/// @param info Read-only platform device metadata snapshot.
/// @satisfies VICTORIOS-SRV-DRV-001-13
static void initPlatformEllesmere(const victorios::ipc::PlatformDeviceInfo& info) noexcept
{
    if ((info.presentMask & 0x20U) == 0U)
        return;
    PlatformRuntimeState& rt     = platformRuntime();
    constexpr uint64_t kBar5Virt = 0x000070000D000000ULL;
    constexpr uint64_t kBar2Virt = 0x000070000D100000ULL;
    constexpr uint64_t kDmaVirt  = 0x000070000D400000ULL;
    const int64_t bar5PhysRaw    = victorios::user::sysQueryFramePhys(victorios::ipc::kDrvCapEllesmereBase);
    const int64_t dmaPhysRaw     = victorios::user::sysQueryFramePhys(victorios::ipc::kDrvCapEllesmereBase + 2U);
    if ((bar5PhysRaw <= 0LL) || (dmaPhysRaw <= 0LL))
        return;
    if (!rt.framesMapped
        && ((victorios::user::sysMapFrame(victorios::ipc::kDrvCapEllesmereBase, kBar5Virt, true) != 0LL)
            || (victorios::user::sysMapFrame(victorios::ipc::kDrvCapEllesmereBase + 1U, kBar2Virt, true) != 0LL)
            || (victorios::user::sysMapFrame(victorios::ipc::kDrvCapEllesmereBase + 2U, kDmaVirt, true) != 0LL))) {
        return;
    }
    const uintptr_t mmioBase = static_cast<uintptr_t>(kBar5Virt);
    const uint32_t srbm      = victorios::hal::VolatileMmio::read32(mmioBase, gpu::amd::ellesmere::kRegSrbmStatus);
    if (srbm == 0xFFFFFFFFU)
        return;
    const victorios::ipc::EllesmerePlatformSlot& slot = info.ellesmere;
    gpu::amd::ellesmere::EllesmereDeviceInfo devInfo {};
    devInfo.bus              = slot.bus;
    devInfo.device           = slot.device;
    devInfo.function         = slot.function;
    devInfo.irqLine          = slot.irqLine;
    devInfo.vendorId         = gpu::amd::ellesmere::kAmdVendorId;
    devInfo.deviceId         = slot.deviceId;
    devInfo.bar0VramPhys     = slot.bar0VramPhys;
    devInfo.bar2DoorbellPhys = slot.bar2DoorbellPhys;
    devInfo.bar5MmioPhys     = static_cast<uint64_t>(bar5PhysRaw);
    if (rt.ellesmere.initialize(mmioBase, devInfo, 0x00800000ULL, 0x00200000ULL)
        != gpu::amd::ellesmere::EllesmereStatus::Ok) {
        return;
    }
    logEllesmereReady(srbm);
    configureEllesmereMec(rt, kBar2Virt, static_cast<uintptr_t>(kDmaVirt), static_cast<uint64_t>(dmaPhysRaw));
    initEllesmereDisplaySurface(drvContext());
}

/// @brief Probe and initialise persistent platform drivers and `ECAM` `RAS` telemetry.
/// @satisfies VICTORIOS-SRV-DRV-001-09
void initOptionalPlatformDevices() noexcept
{
    PlatformRuntimeState& rt = platformRuntime();
    if (!rt.infoMapped) {
        if (victorios::user::sysMapFrame(victorios::ipc::kDrvCapPlatformInfo, kDrvPlatInfoVirt, false) != 0LL)
            return;
        rt.infoMapped = true;
    }
    const victorios::ipc::PlatformDeviceInfo* const mapped
        = __builtin_bit_cast(const victorios::ipc::PlatformDeviceInfo*, static_cast<uintptr_t>(kDrvPlatInfoVirt));
    rt.info             = *mapped;
    rt.xhciReady        = false;
    rt.xhciKbdSlot      = 0U;
    rt.xhciKbdArmed     = false;
    rt.ehciReady[0]     = false;
    rt.ehciReady[1]     = false;
    rt.ehciIntrArmed[0] = false;
    rt.ehciIntrArmed[1] = false;
    rt.bootKbdEp[0]     = victorios::hal::UsbBootHidEndpoint {};
    rt.bootKbdEp[1]     = victorios::hal::UsbBootHidEndpoint {};
    rt.bootMouseEp[0]   = victorios::hal::UsbBootHidEndpoint {};
    rt.bootMouseEp[1]   = victorios::hal::UsbBootHidEndpoint {};
    rt.ellesmereReady   = false;
    rt.usbHidEvents     = 0ULL;
    for (size_t i = 0U; i < 4U; ++i) {
        rt.gk107glReady[i] = false;
        if (rt.gk107glNextVramOff[i] < 0x01000000ULL)
            rt.gk107glNextVramOff[i] = 0x01000000ULL;
    }
    if (rt.ellesmereNextVramOff < 0x01000000ULL)
        rt.ellesmereNextVramOff = 0x01000000ULL;
    logDrvFbStep("[DRV] probe: i801\n");
    initPlatformI801(rt.info);
    logDrvFbStep("[DRV] probe: xhci\n");
    initPlatformXhci(rt.info);
    logDrvFbStep("[DRV] probe: ehci\n");
    initPlatformEhci(rt.info);
    logDrvFbStep("[DRV] probe: hda\n");
    initPlatformHda(rt.info);
    logDrvFbStep("[DRV] probe: gk107gl\n");
    initPlatformGk107gl(rt.info);
    logDrvFbStep("[DRV] probe: ellesmere\n");
    initPlatformEllesmere(rt.info);
    rt.framesMapped = true;
    logDrvFbStep("[DRV] probe: ras\n");
    initPlatformRasDrivers();
    logDrvFbStep("[DRV] platform init done\n");
}
