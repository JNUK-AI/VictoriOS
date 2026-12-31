// @esbmc-sources: userspace/drivers/audio/generic/hda/src/HdaTypes.cpp
// @esbmc-extra-flags: --unwind 20
#include "audio/generic/hda/HdaDriver.hpp"
#include "audio/generic/hda/HdaPcm.hpp"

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
    static uint32_t read32(uintptr_t, uint32_t offset) noexcept
    {
        if (offset == audio::generic::hda::kRegGcap)
            return 0U;
        return 0U;
    }

    static void write32(uintptr_t, uint32_t, uint32_t) noexcept {}
};

} // namespace

int main()
{
    using namespace audio::generic::hda;

    // 1. Symbolic codec verb encoding preserves all fields.
    const uint8_t cad      = __VERIFIER_nondet_uchar();
    const uint8_t nid      = __VERIFIER_nondet_uchar();
    const uint32_t payload = __VERIFIER_nondet_uint();
    uint32_t verb          = 0U;
    if (encodeCodecVerb(cad, nid, payload, verb)) {
        assert(cad < 15U && nid < 128U);
        assert(((verb >> 28U) & 0xFU) == cad);
        assert(((verb >> 20U) & 0x7FU) == nid);
        assert((verb & 0x000FFFFFU) == payload);
    }

    // 2. Symbolic BAR0 decoding enforces 16 kB alignment.
    const uint32_t barLo = __VERIFIER_nondet_uint();
    const uint32_t barHi = __VERIFIER_nondet_uint();
    const uint64_t bar0  = decodeHdaBar0(barLo, barHi);
    if (bar0 != 0ULL) {
        assert((barLo & 0x01U) == 0U);
        assert((bar0 & 0x3FFFULL) == 0ULL);
    }

    // 3. Symbolic DMA bounds enforce 128 B alignment and GCAP.64OK.
    const uint64_t dma  = __VERIFIER_nondet_ulong();
    const uint32_t gcap = __VERIFIER_nondet_uint();
    if (validateHdaDmaLayout(dma, kHdaDmaBytes, gcap)) {
        assert(dma != 0ULL);
        assert((dma & 0x7FULL) == 0ULL);
        if ((gcap & kGcap64Ok) == 0U)
            assert((dma + kHdaDmaBytes - 1ULL) <= 0xFFFFFFFFULL);
    }

    // 4. Probe bounds and uninitialised / 64OK fail-closed guards.
    HdaDeviceInfo info {};
    assert(!probeHdaPci<MockBmcPci>(0U, 32U, 0U, info));
    assert(!probeHdaPci<MockBmcPci>(0U, 0x1BU, 8U, info));
    assert(!probeHdaPci<MockBmcPci>(0U, 0x1BU, 0U, info));

    HdaDriver<MockBmcMmio, 4U> drv;
    uint8_t dummy[16] {};
    uint64_t resp = 0ULL;
    assert(!drv.isInitialized());
    assert(!drv.isOutputStreamRunning());
    assert(!drv.popUnsolicitedEvent(resp));
    assert(drv.sendVerb(0U, 0U, 0U, resp) == HdaStatus::NotInitialized);
    assert(drv.initialize(0U, dummy, 0x10000ULL) == HdaStatus::InvalidArgument);
    assert(drv.initialize(0x1000U, dummy, 0x100000000ULL) == HdaStatus::DmaLayoutError);

    // 5. Symbolic RIRB correlation never accepts unsolicited or wrong-codec entries.
    const uint64_t rirbEntry = __VERIFIER_nondet_ulong();
    if (isMatchingSolicitedResponse(rirbEntry, cad)) {
        assert(cad < 15U);
        assert(!isUnsolicitedRirbEntry(rirbEntry));
        assert(((rirbEntry >> 32U) & kRirbExCodecMask) == cad);
    }

    // 6. Symbolic two-slice PCM ring-wrap copy stays inside kHdaPcmRingBytes.
    const uint32_t writeOff = __VERIFIER_nondet_uint() & (kHdaPcmRingBytes - 1U);
    const uint32_t rawBytes = __VERIFIER_nondet_uint();
    const uint32_t bytes32  = (rawBytes <= kHdaPcmRingBytes) ? (rawBytes & ~3U) : 0U;
    const uint32_t space    = kHdaPcmRingBytes - writeOff;
    const uint32_t first    = (bytes32 <= space) ? bytes32 : space;
    const uint32_t second   = bytes32 - first;
    assert((writeOff + first) <= kHdaPcmRingBytes);
    assert(second <= writeOff);
    assert(((writeOff + bytes32) & (kHdaPcmRingBytes - 1U)) == ((writeOff + bytes32) % kHdaPcmRingBytes));

    // 7. HdaPcmEngine fail-closed guards and mutator coverage.
    HdaPcmEngine<MockBmcMmio, 4U> pcm;
    assert(!pcm.isReady());
    assert(pcm.configureDefaultOutputPath(drv, 0U, dummy, 0x10000ULL) == HdaStatus::InvalidArgument);
    assert(pcm.submitPcmBytes(dummy, 4U) == 0U);
    assert(!pcm.acknowledgeStreamIrq(0U));

#ifdef VICTORIOS_BMC_VACUITY_PROBE
#if defined(CPROVER)
    __CPROVER_assert(0, "VANGUARD_VACUITY_PROBE");
#else
    __ESBMC_assert(0, "VANGUARD_VACUITY_PROBE");
#endif
#endif
    return 0;
}
