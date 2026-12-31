// @esbmc-sources: userspace/drivers/net/intel/i210/src/I210Types.cpp
// @esbmc-extra-flags: --unwind 20
#include "net/intel/i210/I210Driver.hpp"

#include <assert.h>
#include <stddef.h>
#include <stdint.h>

extern "C" uint8_t __VERIFIER_nondet_uchar(void);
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
    static inline bool stickReset { false };

    static uint32_t read32(uintptr_t, uint32_t offset) noexcept
    {
        if (offset == net::intel::i210::kRegCtrl)
            return stickReset ? net::intel::i210::kCtrlRst : 0U;
        return 0U;
    }

    static void write32(uintptr_t, uint32_t, uint32_t) noexcept {}
};

} // namespace

int main()
{
    using namespace net::intel::i210;

    // 1. Symbolic BAR decoding and frame length bounds.
    const uint32_t rawBar = __VERIFIER_nondet_uint();
    const uint32_t bar    = decodeMmioBar(rawBar, kMinBar0Bytes);
    if (bar != 0U) {
        assert((rawBar & 0x01U) == 0U);
        assert((bar & (kMinBar0Bytes - 1U)) == 0U);
    }

    const uint32_t rawLen = __VERIFIER_nondet_uint();
    if (isValidFrameLength(rawLen))
        assert((rawLen >= kMinFrameBytes) && (rawLen <= kMaxFrameBytes));

    // 2. Symbolic MAC validation rejects multicast and zero addresses.
    uint8_t mac[6] {};
    mac[0] = __VERIFIER_nondet_uchar();
    mac[1] = __VERIFIER_nondet_uchar();
    if (isValidMacAddress(mac)) {
        assert((mac[0] & 0x01U) == 0U);
        assert((mac[0] != 0U) || (mac[1] != 0U));
    }

    // 3. Symbolic DMA ring layout bounds.
    const uint64_t dmaPhys = __VERIFIER_nondet_ulong();
    if (isValidDmaRingLayout(dmaPhys, kTotalDmaBytes)) {
        assert(dmaPhys != 0ULL);
        assert((dmaPhys & 0x7FULL) == 0ULL);
        assert((dmaPhys + kTotalDmaBytes - 1ULL) >= dmaPhys);
    }

    // 4. Probe bounds and uninitialised / stuck-reset fail-closed guards.
    I210DeviceInfo info {};
    assert(!probeI210Pci<MockBmcPci>(5U, 32U, 0U, info));
    assert(!probeI210Pci<MockBmcPci>(5U, 0U, 8U, info));
    assert(!probeI210Pci<MockBmcPci>(5U, 0U, 0U, info));

    I210Driver<MockBmcMmio, 4U> drv;
    uint8_t dummy[16] {};
    size_t rxLen = 0U;
    assert(!drv.isInitialized());
    assert(
        drv.receiveFrame(victorios::types::Span<uint8_t>(dummy, sizeof(dummy)), rxLen) == I210Status::NotInitialized);
    assert(drv.initialize(0U, dummy, 0x100000ULL) == I210Status::InvalidArgument);
    assert(drv.initialize(0x1000U, dummy, 0x100004ULL) == I210Status::DmaLayoutError);

    MockBmcMmio::stickReset = true;
    assert(drv.initialize(0x1000U, dummy, 0x100000ULL) == I210Status::Timeout);

#ifdef VICTORIOS_BMC_VACUITY_PROBE
#if defined(CPROVER)
    __CPROVER_assert(0, "VANGUARD_VACUITY_PROBE");
#else
    __ESBMC_assert(0, "VANGUARD_VACUITY_PROBE");
#endif
#endif
    return 0;
}
