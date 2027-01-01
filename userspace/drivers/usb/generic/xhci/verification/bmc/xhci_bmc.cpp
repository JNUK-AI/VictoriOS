// @esbmc-sources: userspace/drivers/usb/generic/xhci/src/XhciTypes.cpp
// @esbmc-extra-flags: --unwind 20
#include "usb/generic/xhci/XhciDriver.hpp"

#include <assert.h>
#include <stddef.h>
#include <stdint.h>

extern "C" uint32_t __VERIFIER_nondet_uint(void);
extern "C" uint64_t __VERIFIER_nondet_ulong(void);

namespace {

struct MockBmcPci {
    static uint32_t readDword(uint16_t) noexcept
    {
        return 0xFFFFFFFFU;
    }

    static void writeDword(uint16_t, uint32_t) noexcept {}
};

struct MockBmcMmio {
    static uint32_t read32(uintptr_t, uint32_t offset) noexcept
    {
        if (offset == usb::generic::xhci::kCapRegCapLength)
            return 0x20U;
        if (offset == usb::generic::xhci::kCapRegRtsoff)
            return 0x1000U;
        if (offset == usb::generic::xhci::kCapRegDboff)
            return 0x2000U;
        if (offset == usb::generic::xhci::kCapRegHcsParams1)
            return 16U;
        if (offset == usb::generic::xhci::kCapRegHccParams1)
            return 0U;
        return 0U;
    }

    static void write32(uintptr_t, uint32_t, uint32_t) noexcept {}
};

} // namespace

int main()
{
    using namespace usb::generic::xhci;

    // 1. Symbolic PORTSC write sanitisation never sets PED or change bits.
    const uint32_t rawPortsc = __VERIFIER_nondet_uint();
    const uint32_t safe      = sanitisePortscWrite(rawPortsc);
    assert((safe & 0x00FE0002U) == 0U);

    // 2. Symbolic BAR0 decoding enforces 64 kB alignment and MMIO type.
    const uint32_t barLo = __VERIFIER_nondet_uint();
    const uint32_t barHi = __VERIFIER_nondet_uint();
    const uint64_t bar0  = decodeXhciBar0(barLo, barHi);
    if (bar0 != 0ULL) {
        assert((barLo & 0x01U) == 0U);
        assert((bar0 & 0xFFFFULL) == 0ULL);
    }

    // 3. Symbolic DMA layout checks AC64 and alignment.
    const uint64_t dma = __VERIFIER_nondet_ulong();
    const uint32_t hcc = __VERIFIER_nondet_uint();
    if (validateXhciDmaLayout(dma, kXhciDmaBytes, hcc)) {
        assert(dma != 0ULL);
        assert((dma & 0x3FULL) == 0ULL);
        if ((hcc & kHccAc64) == 0U)
            assert((dma + kXhciDmaBytes - 1ULL) <= 0xFFFFFFFFULL);
    }

    // 4. Probe bounds and uninitialised / AC64 fail-closed guards.
    XhciDeviceInfo info {};
    assert(!probeXhciPci<MockBmcPci>(0U, 32U, 0U, info));
    assert(!probeXhciPci<MockBmcPci>(0U, 0x14U, 8U, info));
    assert(!probeXhciPci<MockBmcPci>(0U, 0x14U, 0U, info));

    XhciDriver<MockBmcMmio, 4U> drv;
    uint8_t dummy[16] {};
    XhciTrb evt {};
    assert(!drv.isInitialized());
    assert(drv.commandsInFlight() == 0U);
    assert(drv.pollEvent(evt) == XhciStatus::NotInitialized);
    assert(drv.shutdown() == XhciStatus::NotInitialized);
    assert(drv.initialize(0U, dummy, 0x10000ULL) == XhciStatus::InvalidArgument);
    assert(drv.initialize(0x1000U, dummy, 0x100000000ULL) == XhciStatus::DmaLayoutError);

    // 5. Symbolic scratchpad count decode is bounded to 10 bits and pool check rejects missing pages.
    const uint32_t hcs2     = __VERIFIER_nondet_uint();
    const uint16_t spNeeded = decodeMaxScratchpadBuffers(hcs2);
    assert(spNeeded <= 1023U);
    XhciScratchpadPool emptyPool {};
    if (spNeeded > 0U)
        assert(!validateScratchpadPool(emptyPool, spNeeded, hcc));

#ifdef VICTORIOS_BMC_VACUITY_PROBE
#if defined(CPROVER)
    __CPROVER_assert(0, "VANGUARD_VACUITY_PROBE");
#else
    __ESBMC_assert(0, "VANGUARD_VACUITY_PROBE");
#endif
#endif
    return 0;
}
