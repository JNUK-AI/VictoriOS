#include "gpu/nvidia/gk107gl/Gk107glDriver.hpp"

#include <gtest/gtest.h>

#include <array>
#include <cstdint>
#include <map>
#include <vector>

namespace {

struct FakePciIo {
    static inline std::map<uint32_t, uint32_t> regs {};
    static inline uint32_t selectedAddr { 0U };

    static void reset()
    {
        regs.clear();
        selectedAddr = 0U;
    }

    static void seed(uint8_t bus, uint8_t dev, uint8_t func, uint8_t offset, uint32_t val)
    {
        const uint32_t addr = 0x80000000U | (static_cast<uint32_t>(bus) << 16U) | (static_cast<uint32_t>(dev) << 11U)
            | (static_cast<uint32_t>(func) << 8U) | (static_cast<uint32_t>(offset) & 0xFCU);
        regs[addr] = val;
    }

    static uint32_t readDword(uint16_t port) noexcept
    {
        if (port == 0xCF8U)
            return selectedAddr;
        const auto it = regs.find(selectedAddr);
        return (it == regs.end()) ? 0xFFFFFFFFU : it->second;
    }

    static void writeDword(uint16_t port, uint32_t value) noexcept
    {
        if (port == 0xCF8U)
            selectedAddr = value;
        else
            regs[selectedAddr] = value;
    }
};

struct FakeMmio {
    static inline std::map<uint32_t, uint32_t> regs {};
    static inline std::vector<std::pair<uint32_t, uint32_t>> writes {};
    static inline uint32_t boot0Value { gpu::nvidia::gk107gl::kGk107ChipIdValue | 0xA1U };
    static inline uint32_t runlistBusyPolls { 0U };
    static inline uint32_t tlbBusyPolls { 0U };
    static inline uint32_t tempCelsius { 42U };

    static void reset()
    {
        regs.clear();
        writes.clear();
        boot0Value       = gpu::nvidia::gk107gl::kGk107ChipIdValue | 0xA1U;
        runlistBusyPolls = 0U;
        tlbBusyPolls     = 0U;
        tempCelsius      = 42U;
    }

    static uint32_t read32(uintptr_t, uint32_t offset) noexcept
    {
        using namespace gpu::nvidia::gk107gl;
        if (offset == kRegPmcBoot0)
            return boot0Value;
        if (offset == kRegPthermTemp)
            return tempCelsius;
        if (offset == kRegPfifoEngRunlistBase) {
            if (runlistBusyPolls > 0U) {
                --runlistBusyPolls;
                return kPfifoEngRunlistPendingBit;
            }
            return 0U;
        }
        if (offset == kRegMmuInvalidate) {
            if (tlbBusyPolls > 0U) {
                --tlbBusyPolls;
                return 0x80000001U;
            }
            return 0x1U;
        }
        const auto it = regs.find(offset);
        return (it == regs.end()) ? 0U : it->second;
    }

    static void write32(uintptr_t, uint32_t offset, uint32_t value) noexcept
    {
        regs[offset] = value;
        writes.emplace_back(offset, value);
    }
};

void seedBridge(uint8_t bus, uint8_t dev, uint8_t func, uint8_t secBus, bool multiFunc = false)
{
    FakePciIo::seed(bus, dev, func, 0x00U, 0x874710B5U);
    FakePciIo::seed(bus, dev, func, 0x08U, 0x060400BAU);
    FakePciIo::seed(bus, dev, func, 0x0CU, multiFunc ? 0x00810000U : 0x00010000U);
    FakePciIo::seed(
        bus, dev, func, 0x18U, (static_cast<uint32_t>(secBus) << 8U) | (static_cast<uint32_t>(secBus) << 16U));
}

void seedGridK1Gpu(uint8_t bus, uint32_t bar0, uint32_t bar1, uint32_t bar3, uint8_t irqLine)
{
    using namespace gpu::nvidia::gk107gl;
    FakePciIo::seed(
        bus, 0U, 0U, kPciRegVendorDevice, (static_cast<uint32_t>(kGridK1DeviceId) << 16U) | kNvidiaVendorId);
    FakePciIo::seed(bus, 0U, 0U, kPciRegCommandStatus, 0xFFFF0000U);
    FakePciIo::seed(bus, 0U, 0U, kPciRegClassRev, 0x030000A1U);
    FakePciIo::seed(bus, 0U, 0U, kPciRegBar0, bar0);
    FakePciIo::seed(bus, 0U, 0U, kPciRegBar1Low, bar1 | 0x0CU);
    FakePciIo::seed(bus, 0U, 0U, kPciRegBar1Low + 4U, 0U);
    FakePciIo::seed(bus, 0U, 0U, kPciRegBar3Low, bar3 | 0x0CU);
    FakePciIo::seed(bus, 0U, 0U, kPciRegBar3Low + 4U, 0U);
    FakePciIo::seed(
        bus, 0U, 0U, kPciRegSubsys, (static_cast<uint32_t>(kGridK1SubsysDeviceId) << 16U) | kGridK1SubsysVendorId);
    FakePciIo::seed(bus, 0U, 0U, kPciRegInterrupt, 0x00000100U | irqLine);
}

void seedAllFourGridK1Gpus()
{
    // Root port 00:02.0 -> PLX upstream 03:00.0 -> internal bus 04 -> 4 downstream ports (05..08).
    seedBridge(0U, 2U, 0U, 3U);
    seedBridge(3U, 0U, 0U, 4U);
    seedBridge(4U, 0U, 0U, 5U, true);
    seedBridge(4U, 1U, 0U, 6U);
    seedBridge(4U, 2U, 0U, 7U);
    seedBridge(4U, 3U, 0U, 8U);

    seedGridK1Gpu(5U, 0xFA000000U, 0xC8000000U, 0xD0000000U, 55U);
    seedGridK1Gpu(6U, 0xF9000000U, 0xB8000000U, 0xC0000000U, 56U);
    seedGridK1Gpu(7U, 0xF8000000U, 0xA8000000U, 0xB0000000U, 57U);
    seedGridK1Gpu(8U, 0xF7000000U, 0x98000000U, 0xA0000000U, 58U);
}

std::array<uint8_t, 0x80U> makeValidBitVbiosRom()
{
    std::array<uint8_t, 0x80U> rom {};
    rom[0]     = 0x55U;
    rom[1]     = 0xAAU;
    rom[0x18U] = 0x1CU; // PCIR pointer
    rom[0x19U] = 0x00U;
    rom[0x1CU] = 'P';
    rom[0x1DU] = 'C';
    rom[0x1EU] = 'I';
    rom[0x1FU] = 'R';

    // BIT header at 0x20 (length 12, token size 6, token count 2).
    const size_t bit = 0x20U;
    rom[bit + 0U]    = 0xFFU;
    rom[bit + 1U]    = 0xB8U;
    rom[bit + 2U]    = 'B';
    rom[bit + 3U]    = 'I';
    rom[bit + 4U]    = 'T';
    rom[bit + 5U]    = 0x00U;
    rom[bit + 6U]    = 0x00U; // version low
    rom[bit + 7U]    = 0x01U; // version high
    rom[bit + 8U]    = 12U; // header length
    rom[bit + 9U]    = 6U; // token size
    rom[bit + 10U]   = 2U; // token count
    uint32_t sum     = 0U;
    for (size_t i = 0U; i < 11U; ++i)
        sum += rom[bit + i];
    rom[bit + 11U] = static_cast<uint8_t>((256U - (sum & 0xFFU)) & 0xFFU);

    // Token 'B' (BIOS version at 0x50, len 4).
    const size_t tok0 = bit + 12U;
    rom[tok0 + 0U]    = 'B';
    rom[tok0 + 2U]    = 4U;
    rom[tok0 + 4U]    = 0x50U;
    rom[0x50U]        = 0x04U;
    rom[0x51U]        = 0x00U;
    rom[0x52U]        = 0x07U;
    rom[0x53U]        = 0x80U;

    // Token 'D' (DCB table pointer at 0x60, len 2 -> offset 0x70).
    const size_t tok1 = tok0 + 6U;
    rom[tok1 + 0U]    = 'D';
    rom[tok1 + 2U]    = 2U;
    rom[tok1 + 4U]    = 0x60U;
    rom[0x60U]        = 0x70U;
    rom[0x61U]        = 0x00U;
    return rom;
}

} // namespace

TEST(Gk107glTest, DiscoversAllFourGridK1GpusBehindPlxSwitch)
{
    using namespace gpu::nvidia::gk107gl;
    FakePciIo::reset();
    seedAllFourGridK1Gpus();

    Gk107glDeviceInfo found[kMaxGridK1Gpus] {};
    ASSERT_EQ(probeAllGk107glPci<FakePciIo>(found, kMaxGridK1Gpus), 4U);
    EXPECT_EQ(found[0].bus, 5U);
    EXPECT_EQ(found[0].vendorId, kNvidiaVendorId);
    EXPECT_EQ(found[0].deviceId, kGridK1DeviceId);
    EXPECT_EQ(found[0].subsysVendorId, kGridK1SubsysVendorId);
    EXPECT_EQ(found[0].subsysDeviceId, kGridK1SubsysDeviceId);
    EXPECT_EQ(found[0].bar0MmioPhys, 0xFA000000ULL);
    EXPECT_EQ(found[0].bar1VramPhys, 0xC8000000ULL);
    EXPECT_EQ(found[0].bar3InstPhys, 0xD0000000ULL);
    EXPECT_EQ(found[0].irqLine, 55U);
    EXPECT_EQ(found[3].bus, 8U);

    // Reject invalid BDF coordinates.
    Gk107glDeviceInfo bad {};
    EXPECT_FALSE(probeGk107glPci<FakePciIo>(5U, 32U, 0U, bad));
    EXPECT_FALSE(probeGk107glPci<FakePciIo>(5U, 0U, 8U, bad));

    // Enable masks upper 16-bit R/W1C status bits cleanly.
    EXPECT_TRUE(enableGk107glPci<FakePciIo>(found[0]));
    const uint32_t cmdStat = victorios::hal::PciConfigSpace<FakePciIo>::readConfig32(5U, 0U, 0U, kPciRegCommandStatus);
    EXPECT_EQ(cmdStat & kPciCmdMemAndBusMaster, kPciCmdMemAndBusMaster);
    EXPECT_EQ(cmdStat & 0xFFFF0000U, 0U);
}

TEST(Gk107glTest, ParsesValidAndMalformedBitVbiosAndPreservesGop)
{
    using namespace gpu::nvidia::gk107gl;
    const auto validRom = makeValidBitVbiosRom();
    NvidiaVbiosSummary summary {};
    ASSERT_TRUE(parseNvidiaVbiosRom(victorios::types::Span<const uint8_t>(validRom.data(), validRom.size()), summary));
    EXPECT_TRUE(summary.valid);
    EXPECT_EQ(summary.bitHeaderOffset, 0x20U);
    EXPECT_EQ(summary.biosVersion, 0x80070004U);
    EXPECT_EQ(summary.dcbTableOffset, 0x70U);
    EXPECT_EQ(summary.tokenCount, 2U);

    auto badMagic = validRom;
    badMagic[0]   = 0x00U;
    EXPECT_FALSE(parseNvidiaVbiosRom(victorios::types::Span<const uint8_t>(badMagic.data(), badMagic.size()), summary));

    auto badCsum  = validRom;
    badCsum[0x2B] = static_cast<uint8_t>(badCsum[0x2B] ^ 0xFFU);
    EXPECT_FALSE(parseNvidiaVbiosRom(victorios::types::Span<const uint8_t>(badCsum.data(), badCsum.size()), summary));

    auto badDcb  = validRom;
    badDcb[0x60] = 0xFFU;
    badDcb[0x61] = 0x01U;
    EXPECT_FALSE(parseNvidiaVbiosRom(victorios::types::Span<const uint8_t>(badDcb.data(), badDcb.size()), summary));

    GopScanoutInfo gop {};
    GopScanoutInfo req {};
    req.vramOffset  = 0ULL;
    req.width       = 1920U;
    req.height      = 1080U;
    req.pitchPixels = 1920U;
    ASSERT_TRUE(validateGopScanout(req, kBar1VramBytes, gop));
    EXPECT_TRUE(gop.active);
    EXPECT_EQ(gop.byteLength, 1920ULL * 1080ULL * 4ULL);
    req.vramOffset = kBar1VramBytes - 4096ULL;
    EXPECT_FALSE(validateGopScanout(req, kBar1VramBytes, gop));
}

TEST(Gk107glTest, EnforcesKeplerPtePraminTlbFlushAndCarveOut)
{
    using namespace gpu::nvidia::gk107gl;
    FakeMmio::reset();

    EXPECT_TRUE(isValidMmioOffset(kRegPmcBoot0));
    EXPECT_FALSE(isValidMmioOffset(kRegPmcBoot0 + 1U));
    EXPECT_FALSE(isValidMmioOffset(kBar0MmioBytes));

    uint64_t pte = 0ULL;
    ASSERT_TRUE(encodeKeplerPte(0x0000001234567000ULL, kPtePresent | kPteTargetSysmem, pte));
    EXPECT_EQ(decodeKeplerPtePhys(pte), 0x0000001234567000ULL);
    EXPECT_FALSE(encodeKeplerPte(0x0000000000001234ULL, kPtePresent, pte));
    EXPECT_FALSE(encodeKeplerPte(0x0000010000000000ULL, kPtePresent, pte));

    VramCarveOutAllocator alloc;
    ASSERT_TRUE(alloc.configure(kBar1VramBytes, 0x00800000ULL, 0x00200000ULL));
    EXPECT_EQ(alloc.generalBase(), 0x00A00000ULL);
    uint64_t first  = 0ULL;
    uint64_t second = 0ULL;
    ASSERT_TRUE(alloc.allocate(5000ULL, first));
    ASSERT_TRUE(alloc.allocate(4096ULL, second));
    EXPECT_EQ(first, 0x00A00000ULL);
    EXPECT_EQ(second, 0x00A02000ULL);
    EXPECT_FALSE(alloc.allocate(kBar1VramBytes, first));

    ASSERT_TRUE(writePraminWindow<FakeMmio>(0x1000U, 0x00030004ULL, 0xDEADBEEFU));
    uint32_t readback = 0U;
    ASSERT_TRUE(readPraminWindow<FakeMmio>(0x1000U, 0x00030004ULL, readback));
    EXPECT_EQ(readback, 0xDEADBEEFU);
    EXPECT_FALSE(writePraminWindow<FakeMmio>(0x1000U, 0x00030001ULL, 1U));

    FakeMmio::tlbBusyPolls = 2U;
    EXPECT_TRUE((invalidateMmuTlb<FakeMmio, 4U>(0x1000U, 0x00200000ULL)));
    FakeMmio::tlbBusyPolls = 10U;
    EXPECT_FALSE((invalidateMmuTlb<FakeMmio, 4U>(0x1000U, 0x00200000ULL)));
}

TEST(Gk107glTest, WrapsPushbufferWithNopAndRejectsOverlappingBacking)
{
    using namespace gpu::nvidia::gk107gl;
    Gk107glPushRing ring;
    ring.reset();
    const uint32_t payload[10] { 1U, 2U, 3U, 4U, 5U, 6U, 7U, 8U, 9U, 10U };
    for (int i = 0; i < 5; ++i)
        ASSERT_TRUE(ring.appendMethod(kSubchCompute, 0x0200U, victorios::types::Span<const uint32_t>(payload, 10U)));
    EXPECT_EQ(ring.writePointer(), 55U);
    ring.retireTo(1ULL);
    EXPECT_EQ(ring.completedFence(), 1ULL);
    // Next 11-dword method cannot fit in 9 tail slots and wraps with NOPs.
    ASSERT_TRUE(ring.appendMethod(kSubchCompute, 0x0200U, victorios::types::Span<const uint32_t>(payload, 10U)));
    EXPECT_EQ(ring.dwordAt(55U), kKeplerNopWord);
    EXPECT_EQ(ring.writePointer(), 11U);

    alignas(256) uint32_t hwPush[kPushRingDwords] {};
    alignas(128) GpFifoEntry hwGp[kGpFifoEntries] {};
    alignas(8) uint64_t hwFence = 0ULL;
    ChannelRingBacking bad {};
    bad.pushVirt      = hwPush;
    bad.pushGpuAddr   = 0x00A00000ULL;
    bad.gpfifoVirt    = hwGp;
    bad.gpfifoGpuAddr = 0x00A00080ULL; // overlaps pushbuffer
    bad.fenceVirt     = &hwFence;
    bad.fenceGpuAddr  = 0x00A00200ULL;
    bad.userdVirt     = 0x3000U;
    EXPECT_FALSE(ring.bindHardware(bad));
    EXPECT_FALSE(ring.isHardwareBound());
}

TEST(Gk107glTest, ProgramsPdispHead0SurfaceAndExportsFramebuffer)
{
    using namespace gpu::nvidia::gk107gl;
    FakeMmio::reset();

    DisplayModeConfig mode {};
    mode.width             = 1280U;
    mode.height            = 720U;
    mode.pitchPixels       = 1280U;
    mode.vramSurfaceOffset = 0x10000ULL;

    ASSERT_TRUE(programPdispHead0Surface<FakeMmio>(0x1000U, mode, kBar1VramBytes));
    ASSERT_GE(FakeMmio::writes.size(), 7U);
    EXPECT_EQ(FakeMmio::writes.front().first, kRegPdispHead0Lock);
    EXPECT_EQ(FakeMmio::writes.front().second, 1U);
    EXPECT_EQ(FakeMmio::writes.back().first, kRegPdispHead0Lock);
    EXPECT_EQ(FakeMmio::writes.back().second, 0U);

    std::vector<uint8_t> backing(0x400000U, 0U);
    victorios::hal::FramebufferSurface fb {};
    ASSERT_TRUE(exportFramebufferSurface(backing.data(), mode, backing.size(), fb));
    EXPECT_EQ(fb.width, 1280U);
    EXPECT_EQ(fb.height, 720U);
    EXPECT_EQ(fb.pitchPixels, 1280U);

    DisplayModeConfig unaligned = mode;
    unaligned.pitchPixels       = 1282U;
    EXPECT_FALSE(validateDisplayMode(unaligned, kBar1VramBytes));
}

TEST(Gk107glTest, BridgesOpenClQmdDispatchReadsTempAndResetsBounded)
{
    using namespace gpu::nvidia::gk107gl;
    FakeMmio::reset();
    FakePciIo::reset();
    seedAllFourGridK1Gpus();

    Gk107glDeviceInfo info {};
    ASSERT_TRUE(probeGk107glPci<FakePciIo>(5U, 0U, 0U, info));

    // Reject mismatched NV_PMC_BOOT_0 silicon.
    Gk107glDriver<FakeMmio, 4U> drv;
    FakeMmio::boot0Value = 0x117000A2U;
    EXPECT_EQ(drv.initialize(0x2000U, info, 0x00800000ULL, 0x00200000ULL), Gk107glStatus::HardwareMismatch);
    EXPECT_FALSE(drv.isReady());

    FakeMmio::boot0Value = kGk107ChipIdValue | 0xA1U;
    ASSERT_EQ(drv.initialize(0x2000U, info, 0x00800000ULL, 0x00200000ULL), Gk107glStatus::Ok);
    const auto topo = drv.openClBridge().topology();
    static_assert(sizeof(topo) == 16U);
    EXPECT_EQ(topo.bus, 5U);
    EXPECT_EQ(topo.smMajor, 3U);
    EXPECT_EQ(topo.smMinor, 0U);
    EXPECT_EQ(topo.vramTotalMb, 4096U);

    uint32_t tempC = 0U;
    ASSERT_EQ(drv.readDieTemperatureCelsius(tempC), Gk107glStatus::Ok);
    EXPECT_EQ(tempC, 42U);

    uint64_t handle = 0ULL;
    ASSERT_TRUE(drv.openClBridge().registerBuffer(0x00A00000ULL, handle));
    OpenClDispatchDesc desc {};
    desc.programGpuVa    = 0x00004000ULL;
    desc.gridX           = 4U;
    desc.groupX          = 32U;
    desc.boundHandles[0] = handle;
    desc.boundCount      = 1U;
    uint64_t fence       = 0ULL;
    EXPECT_EQ(drv.submitComputeDispatch(desc, fence), Gk107glStatus::NotReady);

    alignas(256) uint32_t hwPush[kPushRingDwords] {};
    alignas(128) GpFifoEntry hwGp[kGpFifoEntries] {};
    alignas(8) uint64_t hwFence = 0ULL;
    ChannelRingBacking backing {};
    backing.pushVirt      = hwPush;
    backing.pushGpuAddr   = 0x00A00000ULL;
    backing.gpfifoVirt    = hwGp;
    backing.gpfifoGpuAddr = 0x00A00100ULL;
    backing.fenceVirt     = &hwFence;
    backing.fenceGpuAddr  = 0x00A00200ULL;
    backing.userdVirt     = 0x3000U;
    FakeMmio::writes.clear();
    ASSERT_EQ(drv.configureComputeChannel(backing), Gk107glStatus::Ok);
    EXPECT_TRUE(drv.isChannelConfigured());

    // Reject oversized shared memory and oversized workgroup.
    auto badShmem              = desc;
    badShmem.sharedMemoryBytes = kKeplerMaxSharedMemBytes + 1U;
    EXPECT_EQ(drv.submitComputeDispatch(badShmem, fence), Gk107glStatus::InvalidArgument);
    auto badWg   = desc;
    badWg.groupX = 2048U;
    EXPECT_EQ(drv.submitComputeDispatch(badWg, fence), Gk107glStatus::InvalidArgument);

    FakeMmio::writes.clear();
    ASSERT_EQ(drv.submitComputeDispatch(desc, fence), Gk107glStatus::Ok);
    EXPECT_EQ(fence, 1ULL);
    ASSERT_EQ(FakeMmio::writes.size(), 1U);
    EXPECT_EQ(FakeMmio::writes[0].first, kRegUserdGpPutOffset);
    EXPECT_EQ(FakeMmio::writes[0].second, 4U);
    EXPECT_EQ(drv.waitComputeFence(fence), Gk107glStatus::Timeout);
    EXPECT_FALSE(drv.openClBridge().releaseBuffer(handle));

    hwFence = UINT64_MAX;
    EXPECT_EQ(drv.waitComputeFence(fence), Gk107glStatus::Timeout);

    hwFence = 1ULL;
    EXPECT_EQ(drv.waitComputeFence(fence), Gk107glStatus::Ok);

    ASSERT_TRUE(drv.openClBridge().releaseBuffer(handle));
    EXPECT_EQ(drv.submitComputeDispatch(desc, fence), Gk107glStatus::InvalidArgument);

    FakeMmio::runlistBusyPolls = 2U;
    EXPECT_EQ(drv.softResetEngines(), Gk107glStatus::Ok);
    EXPECT_FALSE(drv.isChannelConfigured());
    FakeMmio::runlistBusyPolls = 10U;
    EXPECT_EQ(drv.softResetEngines(), Gk107glStatus::Timeout);
}

TEST(Gk107glTest, EncodesKeplerPdeRunlistAndBindsRaminPfifoChannel)
{
    using namespace gpu::nvidia::gk107gl;
    FakeMmio::reset();
    FakePciIo::reset();
    seedAllFourGridK1Gpus();

    KeplerPde pde {};
    ASSERT_TRUE(encodeKeplerPde(0x0000001234567000ULL, KeplerMemTarget::Vram, 2U, pde));
    EXPECT_EQ(decodeKeplerPdeSmallPtPhys(pde), 0x0000001234567000ULL);
    EXPECT_EQ(pde.word1 & 0xFU, (2U << 2U) | 1U);
    EXPECT_FALSE(encodeKeplerPde(0x0000000000001001ULL, KeplerMemTarget::Vram, 0U, pde));
    EXPECT_FALSE(encodeKeplerPde(0x0000000000001000ULL, KeplerMemTarget::None, 0U, pde));
    EXPECT_FALSE(encodeKeplerPde(0x0000000000001000ULL, KeplerMemTarget::Vram, 4U, pde));

    const uint32_t seq[2U] { 0x11223344U, 0x55667788U };
    ASSERT_TRUE(writePraminDwords<FakeMmio>(0x1000U, 0x00800000ULL, victorios::types::Span<const uint32_t>(seq, 2U)));
    EXPECT_FALSE(
        writePraminDwords<FakeMmio>(0x1000U, 0x00800000ULL, victorios::types::Span<const uint32_t>(nullptr, 0U)));

    KeplerRunlistEntry rl {};
    ASSERT_TRUE(encodeRunlistEntry(3U, 0x0020U, rl));
    EXPECT_EQ(rl.word0, 0x00200003U);
    EXPECT_FALSE(encodeRunlistEntry(kMaxPfifoChannels, 0x0020U, rl));

    uint32_t chanWord0 = 0U;
    ASSERT_TRUE(encodeChanCtrlWord0(0x00800000ULL, KeplerMemTarget::Vram, chanWord0));
    EXPECT_EQ(chanWord0, (1U << 31U) | 0x00000800U);
    EXPECT_FALSE(encodeChanCtrlWord0(0x00800100ULL, KeplerMemTarget::Vram, chanWord0));

    KeplerChannelSetupSpec spec {};
    spec.channelId       = 0U;
    spec.engineId        = 0U;
    spec.userdTarget     = KeplerMemTarget::SysmemCoherent;
    spec.raminVramPhys   = 0x00800000ULL;
    spec.pdbVramPhys     = 0x00801000ULL;
    spec.ptVramPhys      = 0x00802000ULL;
    spec.runlistVramPhys = 0x00803000ULL;
    spec.userdPhys       = 0x00200000ULL;
    spec.gpfifoGpuVa     = 0x00201000ULL;

    // Reject invalid channel, engine, and overlapping tables.
    auto bad      = spec;
    bad.channelId = kMaxPfifoChannels;
    EXPECT_EQ((setupKeplerChannelAndRunlist<FakeMmio, 4U>(0x2000U, bad)), Gk107glStatus::InvalidArgument);
    bad          = spec;
    bad.engineId = kMaxPfifoEngines;
    EXPECT_EQ((setupKeplerChannelAndRunlist<FakeMmio, 4U>(0x2000U, bad)), Gk107glStatus::InvalidArgument);
    bad             = spec;
    bad.pdbVramPhys = bad.raminVramPhys;
    EXPECT_EQ((setupKeplerChannelAndRunlist<FakeMmio, 4U>(0x2000U, bad)), Gk107glStatus::InvalidArgument);

    // Timeout on TLB flush and runlist pending bit.
    FakeMmio::tlbBusyPolls = 10U;
    EXPECT_EQ((setupKeplerChannelAndRunlist<FakeMmio, 4U>(0x2000U, spec)), Gk107glStatus::Timeout);
    FakeMmio::tlbBusyPolls     = 0U;
    FakeMmio::runlistBusyPolls = 10U;
    EXPECT_EQ((setupKeplerChannelAndRunlist<FakeMmio, 4U>(0x2000U, spec)), Gk107glStatus::Timeout);

    // Happy path through Gk107glDriver::bindHardwareFifoChannel.
    Gk107glDeviceInfo info {};
    ASSERT_TRUE(probeGk107glPci<FakePciIo>(5U, 0U, 0U, info));
    Gk107glDriver<FakeMmio, 4U> drv;
    ASSERT_EQ(drv.initialize(0x2000U, info, 0x00800000ULL, 0x00200000ULL), Gk107glStatus::Ok);

    alignas(256) uint32_t hwPush[kPushRingDwords] {};
    alignas(128) GpFifoEntry hwGp[kGpFifoEntries] {};
    alignas(8) uint64_t hwFence = 0ULL;
    ChannelRingBacking backing {};
    backing.pushVirt      = hwPush;
    backing.pushGpuAddr   = 0x00202000ULL;
    backing.gpfifoVirt    = hwGp;
    backing.gpfifoGpuAddr = 0x00201000ULL;
    backing.fenceVirt     = &hwFence;
    backing.fenceGpuAddr  = 0x00203000ULL;
    backing.userdVirt     = 0x3000U;

    FakeMmio::writes.clear();
    FakeMmio::runlistBusyPolls = 1U;
    ASSERT_EQ(drv.bindHardwareFifoChannel(spec, backing), Gk107glStatus::Ok);
    EXPECT_TRUE(drv.isChannelConfigured());
    EXPECT_EQ(FakeMmio::regs[kRegPfifoChanCtrlBase], (1U << 31U) | 0x00000800U);
    EXPECT_EQ(FakeMmio::regs[kRegPfifoChanCtrlBase + 4U], 0x00100400U);
    EXPECT_EQ(FakeMmio::regs[kRegPfifoRunlist], 1U);

    OpenClDispatchDesc desc {};
    desc.programGpuVa = 0x00004000ULL;
    desc.gridX        = 1U;
    desc.groupX       = 32U;
    uint64_t fence    = 0ULL;
    ASSERT_EQ(drv.submitComputeDispatch(desc, fence), Gk107glStatus::Ok);
    hwFence = fence;
    EXPECT_EQ(drv.waitComputeFence(fence), Gk107glStatus::Ok);
}
