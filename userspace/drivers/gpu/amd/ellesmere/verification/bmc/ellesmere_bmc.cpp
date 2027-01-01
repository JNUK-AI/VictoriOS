// @esbmc-sources: userspace/drivers/gpu/amd/ellesmere/src/EllesmereTypes.cpp
// @esbmc-extra-flags: --unwind 20
#include "../../src/EllesmereMm.cpp"
#include "gpu/amd/ellesmere/EllesmereDriver.hpp"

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
    static uint32_t read32(uintptr_t, uint32_t) noexcept
    {
        return 0U;
    }

    static void write32(uintptr_t, uint32_t, uint32_t) noexcept {}
};

} // namespace

int main()
{
    using namespace gpu::amd::ellesmere;

    // 1. Symbolic BAR5 decoding enforces 256 kB alignment.
    const uint32_t barLo = __VERIFIER_nondet_uint();
    const uint32_t barHi = __VERIFIER_nondet_uint();
    const uint64_t bar5  = decodeGpuBar(barLo, barHi, kBar5MmioBytes);
    if (bar5 != 0ULL) {
        assert((barLo & 0x01U) == 0U);
        assert((bar5 & (kBar5MmioBytes - 1ULL)) == 0ULL);
    }

    // 2. Symbolic GPUVM PTE encoder preserves physical address and flags.
    const uint64_t phys  = __VERIFIER_nondet_ulong();
    const uint64_t flags = __VERIFIER_nondet_ulong();
    uint64_t pte         = 0ULL;
    if (encodeGpuVmPte(phys, flags, pte)) {
        assert((phys & 0xFFFULL) == 0ULL);
        assert((pte & kPtePhysMask) == phys);
        assert((pte & ~kPtePhysMask) == flags);
    }

    // 3. Symbolic PM4 Type-3 packet header preserves opcode and count.
    const uint8_t opcode = __VERIFIER_nondet_uchar();
    const uint16_t count = __VERIFIER_nondet_ushort();
    uint32_t hdr         = 0U;
    if (encodePm4Type3Header(opcode, count, hdr)) {
        assert((hdr >> 30U) == 3U);
        assert((((hdr >> 16U) & 0x3FFFU) + 1U) == count);
        assert(((hdr >> 8U) & 0xFFU) == opcode);
    }

    // 4. Symbolic AtomBIOS ROM parser remains memory-safe on arbitrary bytes.
    uint8_t rom[kMinAtomBiosBytes] {};
    for (size_t i = 0U; i < 8U; ++i)
        rom[i] = __VERIFIER_nondet_uchar();
    rom[0x48U] = __VERIFIER_nondet_uchar();
    rom[0x49U] = __VERIFIER_nondet_uchar();
    AtomBiosSummary summary {};
    if (parseAtomBiosRom(victorios::types::Span<const uint8_t>(rom, kMinAtomBiosBytes), summary)) {
        assert(summary.valid);
        assert(static_cast<size_t>(summary.cmdTableOffset) < kMinAtomBiosBytes);
        assert(static_cast<size_t>(summary.dataTableOffset) < kMinAtomBiosBytes);
    }

    // 5. Probe bounds and unready fail-closed guards.
    EllesmereDeviceInfo info {};
    assert(!probeEllesmerePci<MockBmcPci>(1U, 32U, 0U, info));
    assert(!probeEllesmerePci<MockBmcPci>(1U, 0U, 8U, info));
    assert(!probeEllesmerePci<MockBmcPci>(1U, 0U, 0U, info));

    EllesmereDriver<MockBmcMmio, 4U> drv;
    uint64_t offset = 0ULL;
    assert(!drv.isReady());
    assert(drv.allocateVram(4096ULL, offset) == EllesmereStatus::NotReady);
    assert(drv.softResetEngines() == EllesmereStatus::NotReady);

    EllesmereOpenClBridge bridge;
    EllesmereCommandRing ring;
    OpenClDispatchDesc desc {};
    uint64_t fence   = 0ULL;
    desc.shaderGpuVa = 0x1000ULL;
    desc.gridX       = 1U;
    desc.groupX      = 64U;
    // Unbound hardware ring must never report submission success.
    assert(!bridge.submitDispatch<MockBmcMmio>(desc, ring, 0x1000U, 0x2000U, fence));
    assert(drv.submitComputeDispatch(desc, fence) == EllesmereStatus::NotReady);
    assert(drv.waitComputeFence(1ULL) == EllesmereStatus::NotReady);
    // Reject overlapping ring and fence GPU addresses.
    volatile uint32_t hwRing[kCommandRingDwords] {};
    volatile uint64_t hwFence = 0ULL;
    assert(!ring.bindHardware(hwRing, 0x2000ULL, &hwFence, 0x2010ULL));
    assert(!ring.isHardwareBound());
    assert(!ring.emitHardwareFence(fence));

    // 6. Symbolic DCE 11.2 pipe offsets, mode alignment, and flip bounds.
    const uint8_t pipe  = __VERIFIER_nondet_uchar();
    const uint32_t pOff = dce11PipeByteOffset(pipe);
    if (pipe < kDceMaxPipes) {
        assert((pOff & 3U) == 0U);
        assert((kRegDceMasterLock + pOff) < kBar5MmioBytes);
    } else {
        assert(pOff == 0xFFFFFFFFU);
    }
    DisplayModeConfig mode {};
    mode.width             = __VERIFIER_nondet_uint();
    mode.height            = __VERIFIER_nondet_uint();
    mode.pitchPixels       = __VERIFIER_nondet_uint();
    mode.vramSurfaceOffset = __VERIFIER_nondet_ulong();
    mode.pipe              = pipe;
    if (validateDisplayMode(mode, kBar0VramBytes)) {
        assert(mode.pipe < kDceMaxPipes);
        assert((mode.pitchPixels & 63U) == 0U);
        assert((mode.vramSurfaceOffset & 0xFFULL) == 0ULL);
        assert(mode.vramSurfaceOffset < kBar0VramBytes);
    }
    const bool flipBadBase = flipDce11PrimarySurface<MockBmcMmio, 4U>(0U, 0U, 0ULL, kBar0VramBytes);
    const bool flipBadPipe = flipDce11PrimarySurface<MockBmcMmio, 4U>(0x1000U, kDceMaxPipes, 0ULL, kBar0VramBytes);
    const bool flipBadOff  = flipDce11PrimarySurface<MockBmcMmio, 4U>(0x1000U, 0U, 0x80ULL, kBar0VramBytes);
    assert(!flipBadBase);
    assert(!flipBadPipe);
    assert(!flipBadOff);

#ifdef VICTORIOS_BMC_VACUITY_PROBE
#if defined(CPROVER)
    __CPROVER_assert(0, "VANGUARD_VACUITY_PROBE");
#else
    __ESBMC_assert(0, "VANGUARD_VACUITY_PROBE");
#endif
#endif
    return 0;
}
