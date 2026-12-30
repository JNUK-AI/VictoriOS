// @esbmc-sources: userspace/drivers/gpu/nvidia/gk107gl/src/Gk107glTypes.cpp
// @esbmc-extra-flags: --unwind 56
#include "../../src/Gk107glMm.cpp"
#include "gpu/nvidia/gk107gl/Gk107glDriver.hpp"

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
    static uint32_t read32(uintptr_t, uint32_t offset) noexcept
    {
        if (offset == gpu::nvidia::gk107gl::kRegPmcBoot0)
            return gpu::nvidia::gk107gl::kGk107ChipIdValue;
        return 0U;
    }

    static void write32(uintptr_t, uint32_t, uint32_t) noexcept {}
};

} // namespace

int main()
{
    using namespace gpu::nvidia::gk107gl;

    // 1. Symbolic BAR0 decoding enforces 16 MB alignment.
    const uint32_t barLo = __VERIFIER_nondet_uint();
    const uint32_t barHi = __VERIFIER_nondet_uint();
    const uint64_t bar0  = decodeNvidiaBar(barLo, barHi, kBar0MmioBytes);
    if (bar0 != 0ULL) {
        assert((barLo & 0x01U) == 0U);
        assert((bar0 & (kBar0MmioBytes - 1ULL)) == 0ULL);
    }

    // 2. Symbolic Kepler PTE encoder round-trips 40-bit physical address.
    const uint64_t phys  = __VERIFIER_nondet_ulong();
    const uint64_t flags = __VERIFIER_nondet_ulong();
    uint64_t pte         = 0ULL;
    if (encodeKeplerPte(phys, flags, pte)) {
        assert((phys & 0xFFFULL) == 0ULL);
        assert((phys & ~kKeplerGpuVaMask) == 0ULL);
        assert(decodeKeplerPtePhys(pte) == phys);
    }

    // 3. Symbolic Kepler method header preserves subchannel, offset, and count.
    const uint8_t subch   = __VERIFIER_nondet_uchar();
    const uint16_t offset = __VERIFIER_nondet_ushort();
    const uint16_t count  = __VERIFIER_nondet_ushort();
    uint32_t hdr          = 0U;
    if (encodeKeplerMethodHeader(subch, offset, count, hdr)) {
        assert((hdr >> 29U) == 1U);
        assert(((hdr >> 16U) & 0x1FFFU) == count);
        assert(((hdr >> 13U) & 0x7U) == subch);
        assert(((hdr & 0xFFFU) << 2U) == offset);
    }

    // 4. Symbolic GPFIFO descriptor round-trips pushbuffer VA and length.
    const uint64_t pushVa = __VERIFIER_nondet_ulong();
    const uint32_t dwCnt  = __VERIFIER_nondet_uint();
    GpFifoEntry entry {};
    if (encodeGpFifoEntry(pushVa, dwCnt, entry)) {
        const uint64_t rebuilt
            = static_cast<uint64_t>(entry.word0) | (static_cast<uint64_t>(entry.word1 & 0xFFU) << 32U);
        assert(rebuilt == pushVa);
        assert((entry.word1 >> 10U) == dwCnt);
    }

    // 5. Symbolic BIT VBIOS parser stays memory-safe on arbitrary untrusted fields.
    uint8_t rom[kMinNvidiaVbiosBytes] {};
    rom[0]     = 0x55U;
    rom[1]     = 0xAAU;
    rom[0x18U] = __VERIFIER_nondet_uchar();
    rom[0x19U] = __VERIFIER_nondet_uchar();
    rom[0x20U] = 0xFFU;
    rom[0x21U] = 0xB8U;
    rom[0x22U] = 'B';
    rom[0x23U] = 'I';
    rom[0x24U] = 'T';
    rom[0x25U] = 0x00U;
    rom[0x28U] = 12U;
    rom[0x29U] = 6U;
    rom[0x2AU] = __VERIFIER_nondet_uchar();
    rom[0x2BU] = __VERIFIER_nondet_uchar();
    for (size_t i = 0x2CU; i < kMinNvidiaVbiosBytes; ++i)
        rom[i] = __VERIFIER_nondet_uchar();
    NvidiaVbiosSummary summary {};
    if (parseNvidiaVbiosRom(victorios::types::Span<const uint8_t>(rom, kMinNvidiaVbiosBytes), summary)) {
        assert(summary.valid);
        assert(summary.bitHeaderOffset == 0x20U);
        assert(static_cast<size_t>(summary.dcbTableOffset) < kMinNvidiaVbiosBytes);
    }
    uint8_t badMagic[kMinNvidiaVbiosBytes] {};
    badMagic[0] = __VERIFIER_nondet_uchar();
    badMagic[1] = __VERIFIER_nondet_uchar();
    assert(!parseNvidiaVbiosRom(victorios::types::Span<const uint8_t>(badMagic, kMinNvidiaVbiosBytes), summary));

    // 6. Probe bounds and unready/unbound fail-closed guards.
    Gk107glDeviceInfo info {};
    assert(!probeGk107glPci<MockBmcPci>(5U, 32U, 0U, info));
    assert(!probeGk107glPci<MockBmcPci>(5U, 0U, 8U, info));
    assert(!probeGk107glPci<MockBmcPci>(5U, 0U, 0U, info));

    Gk107glDriver<MockBmcMmio, 4U> drv;
    uint64_t vramOff = 0ULL;
    assert(!drv.isReady());
    assert(drv.allocateVram(4096ULL, vramOff) == Gk107glStatus::NotReady);
    assert(drv.softResetEngines() == Gk107glStatus::NotReady);

    Gk107glOpenClBridge bridge;
    Gk107glPushRing ring;
    OpenClDispatchDesc desc {};
    uint64_t fence    = 0ULL;
    desc.programGpuVa = 0x1000ULL;
    desc.gridX        = 1U;
    desc.groupX       = 32U;
    assert(!bridge.submitDispatch<MockBmcMmio>(desc, ring, 0x2000U, fence));
    assert(drv.submitComputeDispatch(desc, fence) == Gk107glStatus::NotReady);
    assert(drv.waitComputeFence(1ULL) == Gk107glStatus::NotReady);

    volatile uint32_t hwPush[kPushRingDwords] {};
    volatile GpFifoEntry hwGp[kGpFifoEntries] {};
    volatile uint64_t hwFence = 0ULL;
    ChannelRingBacking badBacking {};
    badBacking.pushVirt      = hwPush;
    badBacking.pushGpuAddr   = 0x2000ULL;
    badBacking.gpfifoVirt    = hwGp;
    badBacking.gpfifoGpuAddr = 0x2080ULL; // overlaps pushbuffer
    badBacking.fenceVirt     = &hwFence;
    badBacking.fenceGpuAddr  = 0x3000ULL;
    badBacking.userdVirt     = 0x4000U;
    assert(!ring.bindHardware(badBacking));
    assert(!ring.isHardwareBound());
    assert(!ring.emitHardwareSemaphore(fence));

    // 7. Stage-2 Kepler PDE, runlist, channel-control, and FIFO fail-closed checks.
    KeplerPde pde {};
    const uint64_t ptPhys  = __VERIFIER_nondet_ulong();
    const uint8_t sizeCode = __VERIFIER_nondet_uchar();
    if (encodeKeplerPde(ptPhys, KeplerMemTarget::Vram, sizeCode, pde)) {
        assert((ptPhys & 0xFFFULL) == 0ULL);
        assert((ptPhys & ~kKeplerGpuVaMask) == 0ULL);
        assert(decodeKeplerPdeSmallPtPhys(pde) == ptPhys);
    }
    KeplerRunlistEntry rl {};
    const uint32_t chid = __VERIFIER_nondet_uint();
    if (encodeRunlistEntry(chid, 0x10U, rl)) {
        assert(chid < kMaxPfifoChannels);
        assert((rl.word0 & 0xFFFU) == chid);
    }
    uint32_t chanWord0 = 0U;
    assert(!encodeChanCtrlWord0(0ULL, KeplerMemTarget::Vram, chanWord0));
    assert(!encodeChanCtrlWord0(0x1000ULL, KeplerMemTarget::None, chanWord0));

    KeplerChannelSetupSpec badSpec {};
    badSpec.channelId       = kMaxPfifoChannels;
    badSpec.engineId        = 0U;
    badSpec.raminVramPhys   = 0x00800000ULL;
    badSpec.pdbVramPhys     = 0x00801000ULL;
    badSpec.ptVramPhys      = 0x00802000ULL;
    badSpec.runlistVramPhys = 0x00803000ULL;
    badSpec.userdPhys       = 0x00200000ULL;
    badSpec.gpfifoGpuVa     = 0x00201000ULL;
    assert((setupKeplerChannelAndRunlist<MockBmcMmio, 4U>(0x1000U, badSpec)) == Gk107glStatus::InvalidArgument);
    badSpec.channelId = 0U;
    badSpec.engineId  = kMaxPfifoEngines;
    assert((setupKeplerChannelAndRunlist<MockBmcMmio, 4U>(0x1000U, badSpec)) == Gk107glStatus::InvalidArgument);
    badSpec.engineId    = 0U;
    badSpec.pdbVramPhys = badSpec.raminVramPhys;
    assert((setupKeplerChannelAndRunlist<MockBmcMmio, 4U>(0x1000U, badSpec)) == Gk107glStatus::InvalidArgument);

#ifdef VICTORIOS_BMC_VACUITY_PROBE
#if defined(CPROVER)
    __CPROVER_assert(0, "VANGUARD_VACUITY_PROBE");
#else
    __ESBMC_assert(0, "VANGUARD_VACUITY_PROBE");
#endif
#endif
    return 0;
}
