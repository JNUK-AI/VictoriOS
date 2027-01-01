#include "DriverPlatformRuntime.hpp"

namespace {

/// @brief Byte offset of the 4 kB Output Device Context inside the reserved `16 kB` `HID` pool.
inline constexpr uint32_t kXhciOutCtxOff = 0x0000U;
/// @brief Byte offset of the 4 kB Input Context inside the reserved `16 kB` `HID` pool.
inline constexpr uint32_t kXhciInCtxOff = 0x1000U;
/// @brief Byte offset of the 16-`TRB` `EP0` control transfer ring inside the `HID` pool.
inline constexpr uint32_t kXhciEp0RingOff = 0x2000U;
/// @brief Byte offset of the 16-`TRB` Interrupt-`IN` transfer ring inside the `HID` pool.
inline constexpr uint32_t kXhciIntrRingOff = 0x2400U;
/// @brief Byte offset of the 256-byte descriptor control transfer buffer inside the `HID` pool.
inline constexpr uint32_t kXhciCtrlBufOff = 0x2800U;
/// @brief Byte offset of the 64-byte Boot keyboard report buffer inside the `HID` pool.
inline constexpr uint32_t kXhciKbdRepOff = 0x2900U;
/// @brief Reserved `HID` `DMA` region size in bytes (`4` pages).
inline constexpr uint32_t kXhciHidPoolBytes = 0x4000U;

/// @brief Return a mutable 32-bit dword pointer into an `xHCI` context slot.
/// @param base Base pointer of Output or Input Context buffer.
/// @param ctxSize Context entry byte stride (`32` or `64`).
/// @param index Context slot index (`0..32`).
/// @return Typed pointer to the first dword of slot `index`.
/// @satisfies VICTORIOS-SRV-DRV-001-29
uint32_t* xhciCtxPtr(uint8_t* base, uint32_t ctxSize, uint32_t index) noexcept
{
    return static_cast<uint32_t*>(static_cast<void*>(base + (index * ctxSize)));
}

/// @brief Yield briefly until at least one monotonic timer tick elapses.
/// @satisfies VICTORIOS-SRV-DRV-001-29
void xhciYieldOneTick() noexcept
{
    const uint64_t start = readDriverTicksFast();
    for (uint32_t i = 0U; i < 2000000U; ++i) {
        if (readDriverTicksFast() > start)
            return;
        // misra-cpp23-exempt: MISRA-M23-039 (best-effort-cleanup) - cooperative yield while polling hardware
        (void)victorios::user::sysYield();
    }
}

/// @brief Poll the `xHCI` event ring until a matching `TRB` type and slot arrive or timeout expires.
/// @param rt Persistent platform runtime state.
/// @param wantType Expected `TRB` type code (`32` transfer, `33` command completion).
/// @param wantSlot Expected slot ID (`0` matches any slot).
/// @param outEvt Receives the matching event `TRB`.
/// @return True when a matching event arrived before the bounded timeout.
/// @satisfies VICTORIOS-SRV-DRV-001-29
bool xhciWaitEvent(
    PlatformRuntimeState& rt, uint32_t wantType, uint8_t wantSlot, usb::generic::xhci::XhciTrb& outEvt) noexcept
{
    for (uint32_t iter = 0U; iter < 50000U; ++iter) {
        usb::generic::xhci::XhciTrb evt {};
        if (rt.xhci.pollEvent(evt) != usb::generic::xhci::XhciStatus::Ok) {
            if ((iter & 0x0FFFU) == 0x0FFFU)
                xhciYieldOneTick();
            continue;
        }
        const uint32_t type = (evt.control >> 10U) & 0x3FU;
        const uint8_t slot  = static_cast<uint8_t>((evt.control >> 24U) & 0xFFU);
        if ((type == wantType) && ((wantSlot == 0U) || (slot == wantSlot))) {
            outEvt = evt;
            return true;
        }
    }
    return false;
}

/// @brief Enqueue one `xHCI` command `TRB` and wait for a successful completion event.
/// @param rt Persistent platform runtime state.
/// @param cmd Command `TRB` payload (`cycle` bit filled by `XhciDriver`).
/// @param outSlot Receives the completion event slot ID on success.
/// @return True when the controller returned completion code `1` (Success).
/// @satisfies VICTORIOS-SRV-DRV-001-29
bool xhciRunCmd(PlatformRuntimeState& rt, const usb::generic::xhci::XhciTrb& cmd, uint8_t& outSlot) noexcept
{
    outSlot = 0U;
    if (rt.xhci.enqueueCommand(cmd) != usb::generic::xhci::XhciStatus::Ok)
        return false;
    usb::generic::xhci::XhciTrb evt {};
    if (!xhciWaitEvent(rt, usb::generic::xhci::kTrbTypeCmdCompletion, 0U, evt))
        return false;
    if (((evt.status >> 24U) & 0xFFU) != 1U)
        return false;
    outSlot = static_cast<uint8_t>((evt.control >> 24U) & 0xFFU);
    return true;
}

/// @brief Append one transfer `TRB` to a 16-entry `xHCI` ring, inserting Link `TRB` wraparound.
/// @param ringVirt Virtual base pointer of the 16-`TRB` ring.
/// @param ringPhys Physical base address of the ring.
/// @param idx Mutable producer index in `[0..14]`.
/// @param cycle Mutable producer cycle state (`0` or `1`).
/// @param trb Transfer `TRB` payload (`cycle` bit overwritten automatically).
/// @satisfies VICTORIOS-SRV-DRV-001-29
void xhciPushRingTrb(
    // misra-cpp23-exempt: MISRA-M23-020 (constexpr-cpp23) - mutates DMA TRB ring via volatile view
    uint8_t* ringVirt, uint64_t ringPhys, uint8_t& idx, uint8_t& cycle, const usb::generic::xhci::XhciTrb& trb) noexcept
{
    auto* ring           = static_cast<volatile usb::generic::xhci::XhciTrb*>(static_cast<void*>(ringVirt));
    const size_t slot    = static_cast<size_t>(idx);
    ring[slot].paramLow  = trb.paramLow;
    ring[slot].paramHigh = trb.paramHigh;
    ring[slot].status    = trb.status;
    ring[slot].control   = (trb.control & ~1U) | static_cast<uint32_t>(cycle);
    idx                  = static_cast<uint8_t>(idx + 1U);
    if (idx >= static_cast<uint8_t>(usb::generic::xhci::kRingTrbCount - 1U)) {
        const size_t linkIdx    = usb::generic::xhci::kRingTrbCount - 1U;
        ring[linkIdx].paramLow  = static_cast<uint32_t>(ringPhys & 0xFFFFFFFFULL);
        ring[linkIdx].paramHigh = static_cast<uint32_t>(ringPhys >> 32U);
        ring[linkIdx].status    = 0U;
        ring[linkIdx].control   = (usb::generic::xhci::kTrbTypeLink << 10U) | (1U << 1U) | static_cast<uint32_t>(cycle);
        cycle                   = static_cast<uint8_t>(static_cast<uint32_t>(cycle) ^ 1U);
        idx                     = 0U;
    }
}

/// @brief Execute one `EP0` control transfer using the reserved 256-byte transfer buffer.
/// @param rt Persistent platform runtime state.
/// @param pkt Eight-byte `USB` setup packet.
/// @param isIn True for `IN` data stage (or ignored when `dataLen == 0`).
/// @param dataLen Data stage length in bytes (`0..256`).
/// @return True when the status stage completed with code `1` (Success) or `13` (Short Packet).
/// @satisfies VICTORIOS-SRV-DRV-001-29
bool xhciControlTransfer(
    PlatformRuntimeState& rt, const victorios::hal::UsbSetupPacket& pkt, bool isIn, uint16_t dataLen) noexcept
{
    uint32_t setupLo = 0U;
    uint32_t setupHi = 0U;
    __builtin_memcpy(&setupLo, &pkt, 4U);
    __builtin_memcpy(&setupHi, static_cast<const uint8_t*>(static_cast<const void*>(&pkt)) + 4U, 4U);
    const uint32_t trt  = (dataLen == 0U) ? 0U : (isIn ? 3U : 2U);
    uint8_t* const ring = rt.xhciHidVirt + kXhciEp0RingOff;
    const uint64_t rPh  = rt.xhciHidPhys + kXhciEp0RingOff;
    const usb::generic::xhci::XhciTrb setupTrb { setupLo, setupHi, 8U, (2U << 10U) | (1U << 6U) | (trt << 16U) };
    xhciPushRingTrb(ring, rPh, rt.xhciEp0Idx, rt.xhciEp0Cycle, setupTrb);
    if (dataLen > 0U) {
        const uint64_t bufPh = rt.xhciHidPhys + kXhciCtrlBufOff;
        const uint32_t dCtrl = (3U << 10U) | (isIn ? (1U << 16U) : 0U);
        const usb::generic::xhci::XhciTrb dataTrb { static_cast<uint32_t>(bufPh & 0xFFFFFFFFULL),
            static_cast<uint32_t>(bufPh >> 32U), static_cast<uint32_t>(dataLen), dCtrl };
        xhciPushRingTrb(ring, rPh, rt.xhciEp0Idx, rt.xhciEp0Cycle, dataTrb);
    }
    const uint32_t statDir = ((dataLen > 0U) && isIn) ? 0U : (1U << 16U);
    const usb::generic::xhci::XhciTrb statTrb { 0U, 0U, 0U, (4U << 10U) | (1U << 5U) | statDir };
    xhciPushRingTrb(ring, rPh, rt.xhciEp0Idx, rt.xhciEp0Cycle, statTrb);
    asm volatile("" ::: "memory");
    victorios::hal::VolatileMmio::write32(
        rt.xhciMmioBase, rt.xhciDbBase + (static_cast<uint32_t>(rt.xhciKbdSlot) * 4U), 1U);
    usb::generic::xhci::XhciTrb evt {};
    if (!xhciWaitEvent(rt, 32U, rt.xhciKbdSlot, evt))
        return false;
    const uint32_t code = (evt.status >> 24U) & 0xFFU;
    return (code == 1U) || (code == 13U);
}

/// @brief When disabled, reset a connected `xHCI` root port and return its negotiated speed ID.
/// @param rt Persistent platform runtime state.
/// @param portIdx Zero-based root hub port index.
/// @param outSpeed Receives `PORTSC` speed ID `[1..5]` on success.
/// @return True when the port is connected and enabled.
/// @satisfies VICTORIOS-SRV-DRV-001-29
bool xhciResetPortForProbe(PlatformRuntimeState& rt, uint8_t portIdx, uint8_t& outSpeed) noexcept
{
    outSpeed              = 0U;
    const uint32_t capLen = victorios::hal::VolatileMmio::read32(rt.xhciMmioBase, 0U) & 0xFFU;
    const uint32_t off    = capLen + 0x400U + (static_cast<uint32_t>(portIdx) * 0x10U);
    uint32_t sts          = victorios::hal::VolatileMmio::read32(rt.xhciMmioBase, off);
    if ((sts & 1U) == 0U)
        return false;
    if ((sts & 2U) == 0U) {
        if (rt.xhci.resetRootPort(portIdx) != usb::generic::xhci::XhciStatus::Ok)
            return false;
        for (uint32_t t = 0U; t < 25U; ++t) {
            xhciYieldOneTick();
            sts = victorios::hal::VolatileMmio::read32(rt.xhciMmioBase, off);
            if (((sts & usb::generic::xhci::kPortscReset) == 0U) && ((sts & 2U) != 0U))
                break;
        }
    }
    if ((sts & 2U) == 0U)
        return false;
    const uint32_t clearBits = usb::generic::xhci::sanitisePortscWrite(sts) | (1U << 21U) | (1U << 17U);
    victorios::hal::VolatileMmio::write32(rt.xhciMmioBase, off, clearBits);
    outSpeed = static_cast<uint8_t>((sts >> 10U) & 0x0FU);
    return outSpeed != 0U;
}

/// @brief Disable an unused `xHCI` device slot and clear its `DCBAA` entry.
/// @param rt Persistent platform runtime state.
/// @param slotId Target `xHCI` slot identifier.
/// @satisfies VICTORIOS-SRV-DRV-001-32
void xhciDisableSlot(PlatformRuntimeState& rt, uint8_t slotId) noexcept
{
    if (slotId == 0U)
        return;
    uint8_t unused = 0U;
    // misra-cpp23-exempt: MISRA-M23-039 (best-effort-cleanup) - best-effort slot cleanup during enumeration
    (void)xhciRunCmd(
        rt, usb::generic::xhci::XhciTrb { 0U, 0U, 0U, (static_cast<uint32_t>(slotId) << 24U) | (10U << 10U) }, unused);
    if ((rt.xhciDmaVirt != nullptr) && (slotId < 128U)) {
        auto* dcbaa   = static_cast<uint64_t*>(static_cast<void*>(rt.xhciDmaVirt));
        dcbaa[slotId] = 0ULL;
    }
}

/// @brief Allocate an `xHCI` device slot and issue `Address Device` for one enabled port.
/// @param rt Persistent platform runtime state.
/// @param portIdx Zero-based root hub port index.
/// @param speed Negotiated `PORTSC` speed ID.
/// @return True when the device entered the Addressed state.
/// @satisfies VICTORIOS-SRV-DRV-001-31
bool xhciAddressPort(PlatformRuntimeState& rt, uint8_t portIdx, uint8_t speed) noexcept
{
    uint8_t slotId = 0U;
    if (!xhciRunCmd(rt, usb::generic::xhci::XhciTrb { 0U, 0U, 0U, 9U << 10U }, slotId) || (slotId == 0U))
        return false;
    if (slotId >= 128U) {
        xhciDisableSlot(rt, slotId);
        return false;
    }
    rt.xhciKbdSlot = slotId;
    for (size_t i = 0U; i < 0x2800U; ++i)
        rt.xhciHidVirt[i] = 0U;
    rt.xhciEp0Idx   = 0U;
    rt.xhciEp0Cycle = 1U;
    auto* dcbaa     = static_cast<uint64_t*>(static_cast<void*>(rt.xhciDmaVirt));
    dcbaa[slotId]   = rt.xhciHidPhys + kXhciOutCtxOff;

    uint8_t* const inBase                     = rt.xhciHidVirt + kXhciInCtxOff;
    xhciCtxPtr(inBase, rt.xhciCtxSize, 0U)[1] = 0x03U;
    uint32_t* const slotCtx                   = xhciCtxPtr(inBase, rt.xhciCtxSize, 1U);
    slotCtx[0]                                = (1U << 27U) | (static_cast<uint32_t>(speed) << 20U);
    slotCtx[1]                                = static_cast<uint32_t>(portIdx + 1U) << 16U;

    const uint32_t initMps   = (speed >= 4U) ? 512U : ((speed == 3U) ? 64U : 8U);
    const uint64_t ep0Phys   = rt.xhciHidPhys + kXhciEp0RingOff;
    uint32_t* const ep0Ctx   = xhciCtxPtr(inBase, rt.xhciCtxSize, 2U);
    ep0Ctx[1]                = (3U << 1U) | (4U << 3U) | (initMps << 16U);
    ep0Ctx[2]                = static_cast<uint32_t>(ep0Phys & 0xFFFFFFFFULL) | 1U;
    ep0Ctx[3]                = static_cast<uint32_t>(ep0Phys >> 32U);
    ep0Ctx[4]                = 8U;
    const uint64_t inCtxPhys = rt.xhciHidPhys + kXhciInCtxOff;
    const usb::generic::xhci::XhciTrb addrCmd { static_cast<uint32_t>(inCtxPhys & 0xFFFFFFFFULL),
        static_cast<uint32_t>(inCtxPhys >> 32U), 0U, (static_cast<uint32_t>(slotId) << 24U) | (11U << 10U) };
    uint8_t unused = 0U;
    return xhciRunCmd(rt, addrCmd, unused);
}

/// @brief Update `EP0` maximum packet size via `Evaluate Context` for Full-Speed devices.
/// @param rt Persistent platform runtime state.
/// @param newMps Maximum packet size read from byte `7` of the device descriptor.
/// @return True when `Evaluate Context` succeeded.
/// @satisfies VICTORIOS-SRV-DRV-001-31
bool xhciUpdateEp0Mps(PlatformRuntimeState& rt, uint16_t newMps) noexcept
{
    uint8_t* const inBase  = rt.xhciHidVirt + kXhciInCtxOff;
    uint8_t* const outBase = rt.xhciHidVirt + kXhciOutCtxOff;
    for (size_t i = 0U; i < 0x1000U; ++i)
        inBase[i] = 0U;
    xhciCtxPtr(inBase, rt.xhciCtxSize, 0U)[1] = 0x02U;
    const uint32_t* const outEp0              = xhciCtxPtr(outBase, rt.xhciCtxSize, 1U);
    uint32_t* const inEp0                     = xhciCtxPtr(inBase, rt.xhciCtxSize, 2U);
    for (size_t w = 0U; w < 8U; ++w)
        inEp0[w] = outEp0[w];
    inEp0[1]                 = (inEp0[1] & 0x0000FFFFU) | (static_cast<uint32_t>(newMps) << 16U);
    const uint64_t inCtxPhys = rt.xhciHidPhys + kXhciInCtxOff;
    const usb::generic::xhci::XhciTrb evalCmd { static_cast<uint32_t>(inCtxPhys & 0xFFFFFFFFULL),
        static_cast<uint32_t>(inCtxPhys >> 32U), 0U, (static_cast<uint32_t>(rt.xhciKbdSlot) << 24U) | (13U << 10U) };
    uint8_t unused = 0U;
    return xhciRunCmd(rt, evalCmd, unused);
}

/// @brief Wait briefly for `xHCI` root ports to finish connect debounce after `HCRST`.
/// @param rt Persistent platform runtime state.
/// @param limit Maximum root port count to inspect.
/// @satisfies VICTORIOS-SRV-DRV-001-31
void waitXhciPortSettle(const PlatformRuntimeState& rt, uint8_t limit) noexcept
{
    const uint32_t capLen = victorios::hal::VolatileMmio::read32(rt.xhciMmioBase, 0U) & 0xFFU;
    bool anyConnected     = false;
    for (uint32_t t = 0U; (t < 12U) && !anyConnected; ++t) {
        for (uint8_t p = 0U; p < limit; ++p) {
            const uint32_t off = capLen + 0x400U + (static_cast<uint32_t>(p) * 0x10U);
            if ((victorios::hal::VolatileMmio::read32(rt.xhciMmioBase, off) & 1U) != 0U) {
                anyConnected = true;
                break;
            }
        }
        if (!anyConnected)
            xhciYieldOneTick();
    }
    xhciYieldOneTick();
    xhciYieldOneTick();
}

/// @brief Log an HDMI-only diagnostic line when a connected `xHCI` port fails keyboard binding.
/// @param portIdx Zero-based root hub port index.
/// @param speed Negotiated `PORTSC` speed ID.
/// @param reason Numeric failure stage code (`1..8`).
/// @satisfies VICTORIOS-SRV-DRV-001-31
void logXhciPortSkip(uint8_t portIdx, uint8_t speed, uint8_t reason) noexcept
{
    static const char kTmpl[] = "[DRV] xhci skip p=00 spd=0 rc=0\n";
    char buf[sizeof(kTmpl)] {};
    for (size_t i = 0U; i < sizeof(kTmpl); ++i)
        buf[i] = kTmpl[i];
    buf[18] = static_cast<char>('0' + static_cast<char>((portIdx / 10U) % 10U));
    buf[19] = static_cast<char>('0' + static_cast<char>(portIdx % 10U));
    buf[25] = static_cast<char>('0' + static_cast<char>(speed % 10U));
    buf[30] = static_cast<char>('0' + static_cast<char>(reason % 10U));
    logDrvFbStep(buf);
}

/// @brief Convert a `USB` endpoint `bInterval` byte into an `xHCI` Endpoint Context `Interval` value.
/// @param bInterval Raw endpoint descriptor `bInterval`.
/// @param speed Negotiated `PORTSC` speed ID.
/// @return Valid `xHCI` exponent encoded in microframes (`125 us`).
/// @satisfies VICTORIOS-SRV-DRV-001-32
uint32_t encodeXhciIntrInterval(uint8_t bInterval, uint8_t speed) noexcept
{
    if ((speed == 1U) || (speed == 2U)) {
        const uint32_t ms = (bInterval == 0U) ? 10U : static_cast<uint32_t>(bInterval);
        uint32_t exp      = 3U;
        uint32_t span     = 1U;
        while ((exp < 10U) && ((span * 2U) <= ms)) {
            span *= 2U;
            ++exp;
        }
        return exp;
    }
    const uint32_t raw = (bInterval > 0U) ? static_cast<uint32_t>(bInterval - 1U) : 3U;
    return (raw <= 15U) ? raw : 15U;
}

/// @brief Configure the Boot keyboard Interrupt-`IN` endpoint context on `rt.xhciKbdSlot`.
/// @param rt Persistent platform runtime state.
/// @param speed Negotiated `PORTSC` speed ID.
/// @param kbdEp Parsed Boot keyboard endpoint descriptor.
/// @return True when `Configure Endpoint` completed cleanly.
/// @satisfies VICTORIOS-SRV-DRV-001-30
bool xhciConfigureKbdEndpoint(
    PlatformRuntimeState& rt, uint8_t speed, const victorios::hal::UsbBootHidEndpoint& kbdEp) noexcept
{
    const uint8_t dci = static_cast<uint8_t>(((static_cast<uint32_t>(kbdEp.endpointAddr) & 0x0FU) * 2U) + 1U);
    if ((dci < 2U) || (dci > 31U))
        return false;
    const uint16_t rawMps = kbdEp.maxPacketSize;
    const uint16_t mps
        = (rawMps >= 8U) ? ((rawMps <= 64U) ? rawMps : static_cast<uint16_t>(64U)) : static_cast<uint16_t>(8U);
    uint8_t* const inBase = rt.xhciHidVirt + kXhciInCtxOff;
    uint8_t* const outBas = rt.xhciHidVirt + kXhciOutCtxOff;
    for (size_t i = 0U; i < 0x1000U; ++i)
        inBase[i] = 0U;
    for (size_t i = 0U; i < 0x0400U; ++i)
        rt.xhciHidVirt[kXhciIntrRingOff + i] = 0U;
    rt.xhciIntrIdx                            = 0U;
    rt.xhciIntrCycle                          = 1U;
    xhciCtxPtr(inBase, rt.xhciCtxSize, 0U)[1] = 1U | (1U << static_cast<uint32_t>(dci));
    uint32_t* const outSlot                   = xhciCtxPtr(outBas, rt.xhciCtxSize, 0U);
    uint32_t* const inSlot                    = xhciCtxPtr(inBase, rt.xhciCtxSize, 1U);
    inSlot[0]                                 = (outSlot[0] & ~(0x1FU << 27U)) | (static_cast<uint32_t>(dci) << 27U);
    inSlot[1]                                 = outSlot[1];
    inSlot[2]                                 = outSlot[2];
    inSlot[3]                                 = outSlot[3];
    const uint64_t intrPhys                   = rt.xhciHidPhys + kXhciIntrRingOff;
    uint32_t* const epCtx                     = xhciCtxPtr(inBase, rt.xhciCtxSize, static_cast<uint32_t>(dci) + 1U);
    epCtx[0]                                  = encodeXhciIntrInterval(kbdEp.interval, speed) << 16U;
    epCtx[1]                                  = (3U << 1U) | (7U << 3U) | (static_cast<uint32_t>(mps) << 16U);
    epCtx[2]                                  = static_cast<uint32_t>(intrPhys & 0xFFFFFFFFULL) | 1U;
    epCtx[3]                                  = static_cast<uint32_t>(intrPhys >> 32U);
    epCtx[4]                                  = (static_cast<uint32_t>(mps) << 16U) | 8U;
    const uint64_t inCtxPhys                  = rt.xhciHidPhys + kXhciInCtxOff;
    const usb::generic::xhci::XhciTrb cfgCmd { static_cast<uint32_t>(inCtxPhys & 0xFFFFFFFFULL),
        static_cast<uint32_t>(inCtxPhys >> 32U), 0U, (static_cast<uint32_t>(rt.xhciKbdSlot) << 24U) | (12U << 10U) };
    uint8_t unused = 0U;
    if (!xhciRunCmd(rt, cfgCmd, unused))
        return false;
    rt.xhciKbdDci = dci;
    rt.xhciKbdMps = mps;
    return true;
}

/// @brief Push one Normal `TRB` sized to `xhciKbdMps` onto the Interrupt-`IN` ring and ring its doorbell.
/// @param rt Persistent platform runtime state.
/// @satisfies VICTORIOS-SRV-DRV-001-30
void xhciArmKbdInterruptTrb(PlatformRuntimeState& rt) noexcept
{
    for (size_t i = 0U; i < 64U; ++i)
        rt.xhciHidVirt[kXhciKbdRepOff + i] = 0U;
    const uint32_t trbLen
        = ((rt.xhciKbdMps >= 8U) && (rt.xhciKbdMps <= 64U)) ? static_cast<uint32_t>(rt.xhciKbdMps) : 8U;
    const uint64_t bufPh = rt.xhciHidPhys + kXhciKbdRepOff;
    const usb::generic::xhci::XhciTrb norm { static_cast<uint32_t>(bufPh & 0xFFFFFFFFULL),
        static_cast<uint32_t>(bufPh >> 32U), trbLen, (1U << 10U) | (1U << 5U) | (1U << 2U) };
    xhciPushRingTrb(
        rt.xhciHidVirt + kXhciIntrRingOff, rt.xhciHidPhys + kXhciIntrRingOff, rt.xhciIntrIdx, rt.xhciIntrCycle, norm);
    asm volatile("" ::: "memory");
    victorios::hal::VolatileMmio::write32(rt.xhciMmioBase, rt.xhciDbBase + (static_cast<uint32_t>(rt.xhciKbdSlot) * 4U),
        static_cast<uint32_t>(rt.xhciKbdDci));
}

/// @brief Emit the boot marker recording a bound `xHCI` Boot-`HID` keyboard.
/// @param portIdx Zero-based root hub port index.
/// @param slotId Assigned `xHCI` slot identifier.
/// @param epAddr Endpoint address byte.
/// @satisfies VICTORIOS-SRV-DRV-001-32
void logXhciKbdBound(uint8_t portIdx, uint8_t slotId, uint8_t epAddr) noexcept
{
    static const char kTmpl[] = "[VICTORIOS] Drv xhci kbd: OK port=00 slot=00 ep=00\n";
    char buf[sizeof(kTmpl)] {};
    for (size_t i = 0U; i < sizeof(kTmpl); ++i)
        buf[i] = kTmpl[i];
    buf[34]                      = static_cast<char>('0' + static_cast<char>((portIdx / 10U) % 10U));
    buf[35]                      = static_cast<char>('0' + static_cast<char>(portIdx % 10U));
    buf[42]                      = static_cast<char>('0' + static_cast<char>((slotId / 10U) % 10U));
    buf[43]                      = static_cast<char>('0' + static_cast<char>(slotId % 10U));
    static constexpr char kHex[] = "0123456789ABCDEF";
    const uint32_t epVal         = static_cast<uint32_t>(epAddr);
    buf[48]                      = kHex[(epVal >> 4U) & 0x0FU];
    buf[49]                      = kHex[epVal & 0x0FU];
    logDrvBootMarker(buf, sizeof(kTmpl) - 1U);
}

/// @brief Clamp a decoded configuration descriptor length to `[9..256]`.
/// @param ctrlBuf Descriptor header buffer holding at least 4 bytes.
/// @return Clamped `wTotalLength` in bytes.
/// @satisfies VICTORIOS-SRV-DRV-001-32
uint16_t clampXhciConfigLen(const uint8_t* ctrlBuf) noexcept
{
    const uint16_t rawLen
        = static_cast<uint16_t>(static_cast<uint32_t>(ctrlBuf[2]) | (static_cast<uint32_t>(ctrlBuf[3]) << 8U));
    if (rawLen < 9U)
        return static_cast<uint16_t>(9U);
    return (rawLen <= 256U) ? rawLen : static_cast<uint16_t>(256U);
}

/// @brief Fetch the configuration descriptor and bind a Boot-`HID` keyboard endpoint when present.
/// @param rt Persistent platform runtime state.
/// @param portIdx Zero-based root hub port index.
/// @param speed Negotiated `PORTSC` speed ID.
/// @return True when a keyboard interface was bound and armed.
/// @satisfies VICTORIOS-SRV-DRV-001-32
bool xhciBindConfigKeyboard(PlatformRuntimeState& rt, uint8_t portIdx, uint8_t speed) noexcept
{
    uint8_t* const ctrlBuf = rt.xhciHidVirt + kXhciCtrlBufOff;
    for (size_t i = 0U; i < 256U; ++i)
        ctrlBuf[i] = 0U;
    if (!xhciControlTransfer(rt, victorios::hal::makeGetDescriptorPacket(2U, 0U, 9U), true, 9U) || (ctrlBuf[0] < 9U)
        || (ctrlBuf[1] != 2U)) {
        logXhciPortSkip(portIdx, speed, 5U);
        return false;
    }
    const uint16_t totalLen = clampXhciConfigLen(ctrlBuf);
    const uint8_t cfgVal    = (ctrlBuf[5] != 0U) ? ctrlBuf[5] : static_cast<uint8_t>(1U);
    if (!xhciControlTransfer(rt, victorios::hal::makeGetDescriptorPacket(2U, 0U, totalLen), true, totalLen)) {
        logXhciPortSkip(portIdx, speed, 5U);
        return false;
    }
    victorios::hal::UsbBootHidEndpoint kbdEp {};
    victorios::hal::UsbBootHidEndpoint mouseEp {};
    if (!victorios::hal::parseUsbBootHidConfig(victorios::types::Span<const uint8_t>(ctrlBuf, totalLen), kbdEp, mouseEp)
        || (kbdEp.valid == 0U)) {
        logXhciPortSkip(portIdx, speed, 6U);
        return false;
    }
    if (!xhciControlTransfer(rt, victorios::hal::makeSetConfigPacket(cfgVal), false, 0U)) {
        logXhciPortSkip(portIdx, speed, 7U);
        return false;
    }
    // misra-cpp23-exempt: MISRA-M23-039 (best-effort-cleanup) - best-effort Boot protocol and idle selection
    (void)xhciControlTransfer(rt, victorios::hal::makeHidSetProtocolPacket(kbdEp.interfaceNum, true), false, 0U);
    // misra-cpp23-exempt: MISRA-M23-039 (best-effort-cleanup) - best-effort idle report suppression
    (void)xhciControlTransfer(rt, victorios::hal::makeHidSetIdlePacket(kbdEp.interfaceNum, 0U), false, 0U);
    if (!xhciConfigureKbdEndpoint(rt, speed, kbdEp)) {
        logXhciPortSkip(portIdx, speed, 8U);
        return false;
    }
    rt.xhciKbdArmed = true;
    xhciArmKbdInterruptTrb(rt);
    logXhciKbdBound(portIdx, rt.xhciKbdSlot, kbdEp.endpointAddr);
    return true;
}

/// @brief Return true when a Full-Speed device descriptor requests a non-default `EP0` `MPS`.
/// @param speed Negotiated `PORTSC` speed ID.
/// @param mps Byte `7` (`bMaxPacketSize0`) of the device descriptor.
/// @return True when `Evaluate Context` must update `EP0` `MPS`.
/// @satisfies VICTORIOS-SRV-DRV-001-32
bool needsFullSpeedEp0Update(uint8_t speed, uint8_t mps) noexcept
{
    return (speed == 1U) && ((mps == 16U) || (mps == 32U) || (mps == 64U));
}

/// @brief Probe one `xHCI` root port for a `USB` Boot-`HID` keyboard, releasing its slot on failure.
/// @param rt Persistent platform runtime state.
/// @param portIdx Zero-based root hub port index.
/// @return True when a Boot keyboard was bound on `portIdx`.
/// @satisfies VICTORIOS-SRV-DRV-001-32
bool xhciTryBindPortKeyboard(PlatformRuntimeState& rt, uint8_t portIdx) noexcept
{
    uint8_t speed = 0U;
    if (!xhciResetPortForProbe(rt, portIdx, speed)) {
        const uint32_t capLen = victorios::hal::VolatileMmio::read32(rt.xhciMmioBase, 0U) & 0xFFU;
        const uint32_t off    = capLen + 0x400U + (static_cast<uint32_t>(portIdx) * 0x10U);
        if ((victorios::hal::VolatileMmio::read32(rt.xhciMmioBase, off) & 1U) != 0U)
            logXhciPortSkip(portIdx, 0U, 1U);
        return false;
    }
    if (!xhciAddressPort(rt, portIdx, speed)) {
        logXhciPortSkip(portIdx, speed, 2U);
        xhciDisableSlot(rt, rt.xhciKbdSlot);
        rt.xhciKbdSlot = 0U;
        return false;
    }
    uint8_t* const ctrlBuf = rt.xhciHidVirt + kXhciCtrlBufOff;
    for (size_t i = 0U; i < 16U; ++i)
        ctrlBuf[i] = 0U;
    if (!xhciControlTransfer(rt, victorios::hal::makeGetDescriptorPacket(1U, 0U, 8U), true, 8U) || (ctrlBuf[0] < 8U)
        || (ctrlBuf[1] != 1U)) {
        logXhciPortSkip(portIdx, speed, 3U);
        xhciDisableSlot(rt, rt.xhciKbdSlot);
        rt.xhciKbdSlot = 0U;
        return false;
    }
    if (needsFullSpeedEp0Update(speed, ctrlBuf[7]) && !xhciUpdateEp0Mps(rt, static_cast<uint16_t>(ctrlBuf[7]))) {
        logXhciPortSkip(portIdx, speed, 4U);
        xhciDisableSlot(rt, rt.xhciKbdSlot);
        rt.xhciKbdSlot = 0U;
        return false;
    }
    if (xhciBindConfigKeyboard(rt, portIdx, speed))
        return true;
    xhciDisableSlot(rt, rt.xhciKbdSlot);
    rt.xhciKbdSlot = 0U;
    return false;
}

/// @brief Return clamped `xHCI` Interrupt-`IN` report transfer length in `[8..64]`.
/// @param mps Negotiated endpoint maximum packet size.
/// @return Valid transfer length in bytes.
/// @satisfies VICTORIOS-SRV-DRV-001-31
uint32_t xhciKbdTrbLen(uint16_t mps) noexcept
{
    return ((mps >= 8U) && (mps <= 64U)) ? static_cast<uint32_t>(mps) : 8U;
}

/// @brief Decode one completed keyboard Interrupt-`IN` `TRB` event and push ASCII input.
/// @param ctx Active driver server context.
/// @param rt Persistent platform runtime state.
/// @param evt Completed `TRB` event matching the bound keyboard endpoint.
/// @satisfies VICTORIOS-SRV-DRV-001-31
void decodeXhciKbdEvent(DriverContext& ctx, PlatformRuntimeState& rt, const usb::generic::xhci::XhciTrb& evt) noexcept
{
    const uint32_t code = (evt.status >> 24U) & 0xFFU;
    if ((code != 1U) && (code != 13U)) {
        rt.xhciKbdArmed = false;
        return;
    }
    const uint32_t rem    = evt.status & 0x00FFFFFFU;
    const uint32_t trbLen = xhciKbdTrbLen(rt.xhciKbdMps);
    const size_t got      = (rem <= trbLen) ? static_cast<size_t>(trbLen - rem) : 0U;
    if (got >= 8U) {
        char ascii[7] {};
        rt.usbHidEvents += rt.usbKbd.decodeReport(
            rt.xhciHidVirt + kXhciKbdRepOff, got, readDriverTicksFast(), ctx.inputQueue, ascii);
        for (size_t k = 0U; (k < sizeof(ascii)) && (ascii[k] != '\0'); ++k)
            processInputByte(ctx, ascii[k]);
    }
    xhciArmKbdInterruptTrb(rt);
}

} // namespace

/// @brief Enumerate connected `xHCI` root ports and bind the first Boot-`HID` keyboard.
/// @param mmioBase Mapped virtual base address of `xHCI` `BAR0`.
/// @param dmaVirt Mapped virtual base address of the `xHCI` `DMA` pool.
/// @param dmaPhys Physical base address of `dmaVirt`.
/// @param dmaBytes Total byte length of the mapped `xHCI` `DMA` pool.
/// @satisfies VICTORIOS-SRV-DRV-001-30
// misra-cpp23-exempt: MISRA-M23-020 (constexpr-cpp23) - stores mutable DMA base for DCBAA and HID rings
void initXhciBootKeyboard(uintptr_t mmioBase, uint8_t* dmaVirt, uint64_t dmaPhys, uint32_t dmaBytes) noexcept
{
    PlatformRuntimeState& rt = platformRuntime();
    rt.xhciKbdSlot           = 0U;
    rt.xhciKbdDci            = 0U;
    rt.xhciKbdArmed          = false;
    if ((dmaVirt == nullptr) || (dmaBytes < 0x6000U))
        return;
    const uint32_t hcc = victorios::hal::VolatileMmio::read32(mmioBase, usb::generic::xhci::kCapRegHccParams1);
    rt.xhciDmaVirt     = dmaVirt;
    rt.xhciHidVirt     = dmaVirt + (dmaBytes - kXhciHidPoolBytes);
    rt.xhciHidPhys     = dmaPhys + static_cast<uint64_t>(dmaBytes - kXhciHidPoolBytes);
    rt.xhciMmioBase    = mmioBase;
    rt.xhciDbBase      = victorios::hal::VolatileMmio::read32(mmioBase, usb::generic::xhci::kCapRegDboff) & ~0x3U;
    rt.xhciCtxSize     = ((hcc & 4U) != 0U) ? 64U : 32U;
    xhciDisableSlot(rt, 1U);
    const uint8_t maxPorts = rt.xhci.maxPorts();
    const uint8_t limit    = (maxPorts <= 32U) ? maxPorts : static_cast<uint8_t>(32U);
    waitXhciPortSettle(rt, limit);
    for (uint8_t p = 0U; p < limit; ++p) {
        if (xhciTryBindPortKeyboard(rt, p))
            return;
    }
    logDrvFbStep("[DRV] xhci kbd: none\n");
}

/// @brief Poll completed `xHCI` events, decode Boot keyboard reports, and re-arm transfers.
/// @param ctx Active driver server context.
/// @satisfies VICTORIOS-SRV-DRV-001-30
void pollXhciBootKeyboard(DriverContext& ctx) noexcept
{
    PlatformRuntimeState& rt = platformRuntime();
    if (!rt.xhciReady)
        return;
    for (uint32_t n = 0U; n < 8U; ++n) {
        usb::generic::xhci::XhciTrb evt {};
        if (rt.xhci.pollEvent(evt) != usb::generic::xhci::XhciStatus::Ok)
            break;
        const uint32_t type = (evt.control >> 10U) & 0x3FU;
        const uint8_t slot  = static_cast<uint8_t>((evt.control >> 24U) & 0xFFU);
        const uint8_t dci   = static_cast<uint8_t>((evt.control >> 16U) & 0x1FU);
        if (rt.xhciKbdArmed && (type == 32U) && (slot == rt.xhciKbdSlot) && (dci == rt.xhciKbdDci))
            decodeXhciKbdEvent(ctx, rt, evt);
    }
}

/// @brief Return and clear a pending `USB` Mac `Cmd` tap or Copilot `F23` diagnostics event.
/// @return True once per detected `USB` diagnostics trigger.
/// @satisfies VICTORIOS-SRV-DRV-001-30
bool consumeUsbDiagEvent() noexcept
{
    return platformRuntime().usbKbd.consumeDiagEvent();
}
