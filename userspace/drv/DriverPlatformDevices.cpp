#include "DriverInternal.hpp"
#include "audio/generic/hda/HdaDriver.hpp"
#include "gpu/amd/ellesmere/EllesmereDriver.hpp"
#include "gpu/nvidia/gk107gl/Gk107glDriver.hpp"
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
        // misra-cpp23-exempt: MISRA-M23-039 (best-effort-cleanup) - best-effort notification, register read, or cleanup
        (void)victorios::user::sysWriteDebug(kOk, sizeof(kOk) - 1U);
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
        // misra-cpp23-exempt: MISRA-M23-039 (best-effort-cleanup) - best-effort notification, register read, or cleanup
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
    usb::generic::xhci::XhciDriver<victorios::hal::VolatileMmio, 200000U> xhci;
    if (xhci.initialize(mmioBase, dmaVirt, dmaPhys, sp) != usb::generic::xhci::XhciStatus::Ok)
        return;
    const bool cmdOk = (xhci.maxPorts() > 0U) && verifyXhciCommands(xhci);
    (void)xhci.shutdown();
    if (cmdOk) {
        static const char kOk[] = "[VICTORIOS] Drv xhci: OK\n";
        // misra-cpp23-exempt: MISRA-M23-039 (best-effort-cleanup) - best-effort notification, register read, or cleanup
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
    waitDriverTicks(2U);
    const uint32_t opBase
        = victorios::hal::VolatileMmio::read32(mmioBase, usb::generic::ehci::kCapRegCapLength) & 0xFFU;
    const bool ok = resetAndEnableEhciPort(ehci, mmioBase, opBase) && runEhciGetDescriptor(ehci, dmaVirt, dmaPhys);
    victorios::hal::VolatileMmio::write32(mmioBase, opBase + usb::generic::ehci::kOpRegUsbCmd, 0U);
    if (ok) {
        static const char kOk[] = "[VICTORIOS] Drv ehci: OK\n";
        // misra-cpp23-exempt: MISRA-M23-039 (best-effort-cleanup) - best-effort notification, register read, or cleanup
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
    audio::generic::hda::HdaDriver<Ring3HdaMmio, 200000U> hda;
    if (hda.initialize(static_cast<uintptr_t>(kMmioAddr), dmaVirt, dmaPhys) != audio::generic::hda::HdaStatus::Ok)
        return;
    waitDriverTicks(2U);
    const uint16_t settledMask = static_cast<uint16_t>(hda.codecMask()
        | (Ring3HdaMmio::read16(static_cast<uintptr_t>(kMmioAddr), audio::generic::hda::kRegStateSts) & 0x7FFFU));
    const uint8_t codec        = findFirstHdaCodec(settledMask);
    uint64_t resp              = 0ULL;
    uint16_t fmt               = 0U;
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
    // misra-cpp23-exempt: MISRA-M23-039 (best-effort-cleanup) - best-effort notification, register read, or cleanup
    (void)victorios::user::sysWriteDebug(kOk, sizeof(kOk) - 1U);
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
    (void)drv.loadVbios(victorios::types::Span<const uint8_t>(promBuf, sizeof(promBuf)));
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
    // misra-cpp23-exempt: MISRA-M23-039 (best-effort-cleanup) - best-effort notification, register read, or cleanup
    (void)victorios::user::sysWriteDebug(buf, sizeof(kTmpl) - 1U);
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
        // misra-cpp23-exempt: MISRA-M23-039 (best-effort-cleanup) - best-effort notification, register read, or cleanup
        (void)victorios::user::sysWriteDebug(kFifoOk, sizeof(kFifoOk) - 1U);
    }
    return st;
}

/// @brief Initialise one `NVIDIA` `GK107GL` `GPU` and configure its Stage-2 `PFIFO` channel.
/// @param slot Read-only `PCI` and `BAR` aperture descriptor for this `GPU`.
/// @param idx Zero-based board `GPU` index `[0..3]`.
/// @satisfies VICTORIOS-SRV-DRV-001-11
static void initSingleGk107gl(const victorios::ipc::Gk107glPlatformSlot& slot, size_t idx) noexcept
{
    const uint32_t mmioCap    = static_cast<uint32_t>(18U + (idx * 2U));
    const uint32_t dmaCap     = mmioCap + 1U;
    const uint64_t mmioVirt   = 0x0000700008000000ULL + (static_cast<uint64_t>(idx) * 0x01200000ULL);
    const uint64_t dmaVirt    = mmioVirt + 0x01000000ULL;
    const int64_t mmioPhysRaw = victorios::user::sysQueryFramePhys(mmioCap);
    const int64_t dmaPhysRaw  = victorios::user::sysQueryFramePhys(dmaCap);
    if ((mmioPhysRaw <= 0LL) || (dmaPhysRaw <= 0LL) || (victorios::user::sysMapFrame(mmioCap, mmioVirt, true) != 0LL)
        || (victorios::user::sysMapFrame(dmaCap, dmaVirt, true) != 0LL)) {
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

    gpu::nvidia::gk107gl::Gk107glDriver<victorios::hal::VolatileMmio, 200000U> drv;
    const uintptr_t mmioBase = static_cast<uintptr_t>(mmioVirt);
    if (drv.initialize(mmioBase, info, 0x00800000ULL, 0x00200000ULL) != gpu::nvidia::gk107gl::Gk107glStatus::Ok)
        return;
    uint32_t tempC = 0U;
    (void)drv.readDieTemperatureCelsius(tempC);
    tryLoadGk107glPromVbios(drv, mmioBase);
    static const char kOk[] = "[VICTORIOS] Drv gk107gl: OK\n";
    // misra-cpp23-exempt: MISRA-M23-039 (best-effort-cleanup) - best-effort notification, register read, or cleanup
    (void)victorios::user::sysWriteDebug(kOk, sizeof(kOk) - 1U);
    const gpu::nvidia::gk107gl::Gk107glStatus fifoSt
        = bindGk107glStage2Fifo(drv, static_cast<uintptr_t>(dmaVirt), static_cast<uint64_t>(dmaPhysRaw));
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
    // misra-cpp23-exempt: MISRA-M23-039 (best-effort-cleanup) - best-effort notification, register read, or cleanup
    (void)victorios::user::sysWriteDebug(buf, sizeof(kTmpl) - 1U);
}

/// @brief Initialise `AMD` Ellesmere `GPU` and configure its `MEC` queue via capability slots `26..28`.
/// @param info Read-only platform device metadata snapshot.
/// @satisfies VICTORIOS-SRV-DRV-001-13
static void initPlatformEllesmere(const victorios::ipc::PlatformDeviceInfo& info) noexcept
{
    if ((info.presentMask & 0x20U) == 0U)
        return;
    constexpr uint64_t kBar5Virt = 0x000070000D000000ULL;
    constexpr uint64_t kBar2Virt = 0x000070000D100000ULL;
    constexpr uint64_t kDmaVirt  = 0x000070000D400000ULL;
    const int64_t bar5PhysRaw    = victorios::user::sysQueryFramePhys(26U);
    const int64_t dmaPhysRaw     = victorios::user::sysQueryFramePhys(28U);
    if ((bar5PhysRaw <= 0LL) || (dmaPhysRaw <= 0LL) || (victorios::user::sysMapFrame(26U, kBar5Virt, true) != 0LL)
        || (victorios::user::sysMapFrame(27U, kBar2Virt, true) != 0LL)
        || (victorios::user::sysMapFrame(28U, kDmaVirt, true) != 0LL)) {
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
    gpu::amd::ellesmere::EllesmereDriver<victorios::hal::VolatileMmio, 200000U> drv;
    if (drv.initialize(mmioBase, devInfo, 0x00800000ULL, 0x00200000ULL) != gpu::amd::ellesmere::EllesmereStatus::Ok)
        return;
    logEllesmereReady(srbm);
    uint8_t* const dmaPtr  = __builtin_bit_cast(uint8_t*, static_cast<uintptr_t>(kDmaVirt));
    const uint64_t dmaPhys = static_cast<uint64_t>(dmaPhysRaw);
    gpu::amd::ellesmere::MecQueueBacking backing {};
    backing.ringVirt     = static_cast<volatile uint32_t*>(static_cast<void*>(dmaPtr));
    backing.ringGpuAddr  = dmaPhys;
    backing.fenceVirt    = static_cast<volatile uint64_t*>(static_cast<void*>(dmaPtr + 0x1000U));
    backing.fenceGpuAddr = dmaPhys + 0x1000ULL;
    backing.doorbellVirt = static_cast<uintptr_t>(kBar2Virt);
    if (drv.configureMecQueue(backing) == gpu::amd::ellesmere::EllesmereStatus::Ok) {
        static const char kMecOk[] = "[VICTORIOS] Drv ellesmere mec: OK\n";
        // misra-cpp23-exempt: MISRA-M23-039 (best-effort-cleanup) - best-effort notification, register read, or cleanup
        (void)victorios::user::sysWriteDebug(kMecOk, sizeof(kMecOk) - 1U);
    }
}

/// @brief Probe and initialise optional `SMBus`, `xHCI`, `EHCI`, `HDA`, `GK107GL`, and Ellesmere platform drivers.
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
    initPlatformGk107gl(info);
    initPlatformEllesmere(info);
}
