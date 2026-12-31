// @esbmc-sources: userspace/drivers/usb/generic/ehci/src/EhciTypes.cpp
// @esbmc-extra-flags: --unwind 20
#include "usb/generic/ehci/EhciDriver.hpp"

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
        if (offset == usb::generic::ehci::kCapRegCapLength)
            return 0x20U;
        if (offset == usb::generic::ehci::kCapRegHccParams)
            return 0U;
        return 0U;
    }

    static void write32(uintptr_t, uint32_t, uint32_t) noexcept {}
};

} // namespace

int main()
{
    using namespace usb::generic::ehci;

    // 1. Symbolic PORTSC write sanitisation clears change bits.
    const uint32_t rawPortsc = __VERIFIER_nondet_uint();
    assert((sanitiseEhciPortsc(rawPortsc) & kPortscChangeMask) == 0U);

    // 2. Symbolic BAR0 decoding enforces 1 kB alignment and MMIO type.
    const uint32_t rawBar0 = __VERIFIER_nondet_uint();
    const uint32_t bar0    = decodeEhciBar0(rawBar0);
    if (bar0 != 0U) {
        assert((rawBar0 & 0x01U) == 0U);
        assert((bar0 & 0x3FFU) == 0U);
    }

    // 3. Symbolic EECP extraction guarantees >= 0x40 alignment or zero.
    const uint32_t hcc = __VERIFIER_nondet_uint();
    const uint8_t eecp = extractEhciEecpOffset(hcc);
    if (eecp != 0U)
        assert((eecp >= 0x40U) && ((eecp & 3U) == 0U));

    // 4. Symbolic DMA validation enforces alignment and 32-bit cap.
    const uint64_t dma = __VERIFIER_nondet_ulong();
    if (isValidEhciDma(dma, kEhciDmaBytes, hcc)) {
        assert(dma != 0ULL);
        assert((dma & 0xFFFULL) == 0ULL);
        if ((hcc & kHcc64Bit) == 0U)
            assert((dma + kEhciDmaBytes - 1ULL) <= 0xFFFFFFFFULL);
    }

    // 5. Probe bounds and fail-closed guards.
    EhciDeviceInfo info {};
    assert(!probeEhciPci<MockBmcPci>(0U, 32U, 0U, info));
    assert(!probeEhciPci<MockBmcPci>(0U, 0x1AU, 8U, info));
    assert(!probeEhciPci<MockBmcPci>(0U, 0x1AU, 0U, info));

    EhciDriver<MockBmcMmio, 4U> drv;
    uint8_t dummy[16] {};
    EhciEndpointConfig ep {};
    assert(!drv.isInitialized());
    assert(drv.isDmaQuiesced());
    assert(drv.submitAsyncQtd(ep, 0U, 0x1000ULL) == EhciStatus::NotInitialized);
    assert(drv.initialize(0U, dummy, 0x10000ULL) == EhciStatus::InvalidArgument);
    assert(drv.initialize(0x1000U, dummy, 0x100000000ULL) == EhciStatus::DmaLayoutError);

    // 5. Symbolic QTD buffer list respects five-page limit and AC64 cap.
    const uint64_t bufPhys = __VERIFIER_nondet_ulong();
    const uint32_t len     = __VERIFIER_nondet_uint();
    uint32_t bufs[5] {};
    uint32_t exts[5] {};
    if (populateEhciQtdBuffers(bufPhys, len, (hcc & kHcc64Bit) != 0U, bufs, exts) && (len > 0U)) {
        assert(bufPhys != 0ULL);
        assert(len <= ((4096U - (bufPhys & 0xFFFU)) + (4U * 4096U)));
    }

#ifdef VICTORIOS_BMC_VACUITY_PROBE
#if defined(CPROVER)
    __CPROVER_assert(0, "VANGUARD_VACUITY_PROBE");
#else
    __ESBMC_assert(0, "VANGUARD_VACUITY_PROBE");
#endif
#endif
    return 0;
}
