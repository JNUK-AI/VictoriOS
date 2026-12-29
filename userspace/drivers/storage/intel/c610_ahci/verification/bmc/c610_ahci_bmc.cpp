// @esbmc-sources: userspace/drivers/storage/intel/c610_ahci/src/C610AhciTypes.cpp
// @esbmc-extra-flags: --unwind 20
#include "storage/intel/c610_ahci/C610AhciDriver.hpp"

#include <assert.h>
#include <stddef.h>
#include <stdint.h>

extern "C" uint8_t __VERIFIER_nondet_uchar(void);
extern "C" uint16_t __VERIFIER_nondet_ushort(void);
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
    static inline uint32_t cap { storage::intel::c610_ahci::kCapS64a };
    static inline uint32_t cap2 { 0U };
    static inline uint32_t bohc { 0U };

    static uint32_t read32(uintptr_t, uint32_t offset) noexcept
    {
        if (offset == storage::intel::c610_ahci::kRegCap)
            return cap;
        if (offset == storage::intel::c610_ahci::kRegCap2)
            return cap2;
        if (offset == storage::intel::c610_ahci::kRegBohc)
            return bohc;
        return 0U;
    }

    static void write32(uintptr_t, uint32_t offset, uint32_t value) noexcept
    {
        if (offset == storage::intel::c610_ahci::kRegBohc)
            bohc = value;
    }
};

} // namespace

int main()
{
    using namespace storage::intel::c610_ahci;

    // 1. Symbolic BAR5 decoding and R/W1C command masking.
    const uint32_t rawBar5 = __VERIFIER_nondet_uint();
    const uint32_t abar    = decodeAbarBar5(rawBar5);
    if (abar != 0U) {
        assert((rawBar5 & 0x01U) == 0U);
        assert((abar & 0x7FFU) == 0U);
    }

    const uint32_t rawCmd = __VERIFIER_nondet_uint();
    const uint32_t newCmd = enableAhciCommandBits(rawCmd);
    assert((newCmd & 0xFFFF0000U) == 0U);
    assert((newCmd & kPciCmdMemAndBusMaster) == kPciCmdMemAndBusMaster);

    // 2. Symbolic port offset bounds for 2 kB and 4 kB apertures.
    const uint8_t port  = __VERIFIER_nondet_uchar();
    const uint32_t preg = __VERIFIER_nondet_uint();
    uint32_t outOff     = 0U;
    if (computePortRegOffset(port, preg, kMinAbarBytes, outOff)) {
        assert(port < kMaxPorts2k);
        assert(outOff + 4U <= kMinAbarBytes);
    }
    if (computePortRegOffset(port, preg, kStdAbarBytes, outOff)) {
        assert(port < kMaxPorts4k);
        assert(outOff + 4U <= kStdAbarBytes);
    }

    // 3. Symbolic DMA bounds against CAP.S64A.
    const uint64_t dmaPhys = __VERIFIER_nondet_ulong();
    const uint32_t capReg  = __VERIFIER_nondet_uint();
    if (isDmaRangeValid(dmaPhys, 8192ULL, capReg)) {
        assert(dmaPhys != 0ULL);
        assert((dmaPhys + 8191ULL) >= dmaPhys);
        if ((capReg & kCapS64a) == 0U)
            assert((dmaPhys + 8191ULL) <= 0xFFFFFFFFULL);
    }

    // 4. Probe bounds and uninitialised fail-closed guards.
    C610AhciDeviceInfo info {};
    assert(!probeC610AhciPci<MockBmcPci>(0U, 32U, 0U, info));
    assert(!probeC610AhciPci<MockBmcPci>(0U, 0x11U, 8U, info));
    assert(!probeC610AhciPci<MockBmcPci>(0U, 0x11U, 4U, info));

    C610AhciDriver<MockBmcMmio, 4U> drv;
    uint8_t dummy[16] {};
    assert(!drv.isInitialized());
    assert(drv.sectorCount() == 0ULL);
    assert(drv.flush() == AhciStatus::NotInitialized);
    assert(drv.initialize(0U, kMinAbarBytes, dummy, 0x1000ULL, 0U) == AhciStatus::InvalidArgument);
    assert(drv.initialize(0x1000U, kMinAbarBytes, dummy, 0x1000ULL, kMaxPorts2k) == AhciStatus::InvalidArgument);

    // 5. High DMA address rejected when CAP.S64A is clear; stuck BOS times out.
    MockBmcMmio::cap = 0U;
    assert(drv.initialize(0x1000U, kStdAbarBytes, dummy, 0x100000000ULL, 0U) == AhciStatus::DmaRangeError);
    MockBmcMmio::cap  = kCapS64a;
    MockBmcMmio::cap2 = kCap2Boh;
    MockBmcMmio::bohc = kBohcBos;
    assert(drv.initialize(0x1000U, kStdAbarBytes, dummy, 0x100000000ULL, 0U) == AhciStatus::HandoffTimeout);

#ifdef VICTORIOS_BMC_VACUITY_PROBE
#if defined(CPROVER)
    __CPROVER_assert(0, "VANGUARD_VACUITY_PROBE");
#else
    __ESBMC_assert(0, "VANGUARD_VACUITY_PROBE");
#endif
#endif
    return 0;
}
