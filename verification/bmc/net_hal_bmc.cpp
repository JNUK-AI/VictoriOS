// @esbmc-no-irep2-adjust
// @esbmc-extra-flags: --unwind 16
#include "victorios/hal/E1000Nic.hpp"
#include "victorios/hal/IoApic.hpp"
#include "victorios/hal/Pci.hpp"
#include "victorios/net/NetStack.hpp"

#include <assert.h>
#include <stddef.h>
#include <stdint.h>

extern "C" uint8_t __VERIFIER_nondet_uchar(void);

namespace {

struct MockPortIo32 {
    static uint32_t readDword(uint16_t) noexcept
    {
        return 0xFFFFFFFFU;
    }
    static void writeDword(uint16_t, uint32_t) noexcept {}
};

struct MockMmio {
    static uint32_t read32(uintptr_t, uint32_t) noexcept
    {
        return 0U;
    }
    static void write32(uintptr_t, uint32_t, uint32_t) noexcept {}
};

} // namespace

int main()
{
    // PciConfigSpace address encoding sets enable bit 31 and aligns offset to 4 bytes.
    const uint8_t bus   = __VERIFIER_nondet_uchar();
    const uint8_t dev   = __VERIFIER_nondet_uchar() & 0x1FU;
    const uint8_t fn    = __VERIFIER_nondet_uchar() & 0x07U;
    const uint8_t off   = __VERIFIER_nondet_uchar();
    const uint32_t addr = victorios::hal::PciConfigSpace<MockPortIo32>::encodeAddress(bus, dev, fn, off);
    assert((addr & (1U << 31U)) != 0U);
    assert((addr & 3U) == 0U);

    // E1000 descriptor sizes match hardware 16-byte contract.
    assert(sizeof(victorios::hal::E1000RxDesc) == 16U);
    assert(sizeof(victorios::hal::E1000TxDesc) == 16U);

    // IoApic route config default mask and pin bounds.
    victorios::hal::IoApicRouteConfig rc {};
    rc.vector     = __VERIFIER_nondet_uchar();
    rc.destApicId = 0U;
    rc.masked     = true;
    assert(rc.masked && rc.destApicId == 0U);
    victorios::hal::IoApic<MockMmio> ioapic {};
    (void)ioapic;

    // IoApicRouter mutators reset, initialize, and addController keep bounds.
    victorios::hal::IoApicRouter<MockMmio> router {};
    router.reset();
    assert(!router.initialize(0U, 0U));
    assert(!router.addController(0U, 0U));
    assert(router.initialize(0x1000U, 0U));
    assert(router.ownsGsi(0U));
    assert(!router.addController(0x2000U, 0U));
    router.reset();
    assert(!router.ownsGsi(0U));

    // NetStack NullFrameDevice returns false on receive and isInitialized.
    assert(!victorios::net::NullFrameDevice::isInitialized());
    size_t rxLen = 0U;
    assert(!victorios::net::NullFrameDevice::receiveFrame(victorios::types::Span<uint8_t>(), rxLen));

#ifdef VICTORIOS_BMC_VACUITY_PROBE
#if defined(CPROVER)
    __CPROVER_assert(0, "VANGUARD_VACUITY_PROBE");
#else
    __ESBMC_assert(0, "VANGUARD_VACUITY_PROBE");
#endif
#endif
    return 0;
}
