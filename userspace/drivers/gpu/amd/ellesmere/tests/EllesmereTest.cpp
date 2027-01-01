#include "gpu/amd/ellesmere/EllesmereDriver.hpp"

#include <gtest/gtest.h>

#include <array>
#include <cstdint>
#include <cstring>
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
    static inline uint32_t srbmBusyPolls { 0U };
    static inline uint32_t dcePendingReg { 0U };
    static inline uint32_t dcePendingPolls { 0U };

    static void reset()
    {
        regs.clear();
        writes.clear();
        srbmBusyPolls   = 0U;
        dcePendingReg   = 0U;
        dcePendingPolls = 0U;
    }

    static uint32_t read32(uintptr_t, uint32_t offset) noexcept
    {
        if (offset == gpu::amd::ellesmere::kRegSrbmStatus) {
            if (srbmBusyPolls > 0U) {
                --srbmBusyPolls;
                return gpu::amd::ellesmere::kSrbmResetEngines;
            }
            return 0U;
        }
        if ((offset == dcePendingReg) && (dcePendingPolls > 0U)) {
            --dcePendingPolls;
            return 1U;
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

void seedEllesmereBehindBridge()
{
    using namespace gpu::amd::ellesmere;
    // Root port 00:03.2 bridges bus 00 to secondary bus 01.
    FakePciIo::seed(0U, 3U, 0U, 0x00U, 0x2F088086U);
    FakePciIo::seed(0U, 3U, 0U, 0x0CU, 0x00810000U); // multi-function bridge
    FakePciIo::seed(0U, 3U, 2U, 0x00U, 0x2F0A8086U);
    FakePciIo::seed(0U, 3U, 2U, 0x08U, 0x06040002U); // PCI-to-PCI bridge
    FakePciIo::seed(0U, 3U, 2U, 0x0CU, 0x00010000U); // header type 1
    FakePciIo::seed(0U, 3U, 2U, 0x18U, 0x00010100U); // primary=0, secondary=1, subordinate=1

    // Host GPU at 01:00.0 (1002:67df, BAR0=0xc0000000, BAR2=0xd0000000, BAR5=0xfbe00000, IRQ=49).
    FakePciIo::seed(1U, 0U, 0U, kPciRegVendorDevice, 0x67DF1002U);
    FakePciIo::seed(1U, 0U, 0U, kPciRegCommandStatus, 0x00100000U);
    FakePciIo::seed(1U, 0U, 0U, kPciRegClassRev, 0x030000C7U);
    FakePciIo::seed(1U, 0U, 0U, kPciRegBar0Low, 0xC000000CU);
    FakePciIo::seed(1U, 0U, 0U, kPciRegBar0Low + 4U, 0x00000000U);
    FakePciIo::seed(1U, 0U, 0U, kPciRegBar2Low, 0xD000000CU);
    FakePciIo::seed(1U, 0U, 0U, kPciRegBar2Low + 4U, 0x00000000U);
    FakePciIo::seed(1U, 0U, 0U, kPciRegBar5, 0xFBE00000U);
    FakePciIo::seed(1U, 0U, 0U, kPciRegInterrupt, 0x00000131U);
}

std::array<uint8_t, gpu::amd::ellesmere::kMinAtomBiosBytes> makeValidAtomBiosRom()
{
    std::array<uint8_t, gpu::amd::ellesmere::kMinAtomBiosBytes> rom {};
    rom[0]     = 0x55U;
    rom[1]     = 0xAAU;
    rom[0x48U] = 0x20U; // ATOM ROM header offset (>= 0x20, disjoint from pointer at 0x48)
    rom[0x49U] = 0x00U;
    rom[0x24U] = 'A';
    rom[0x25U] = 'T';
    rom[0x26U] = 'O';
    rom[0x27U] = 'M';
    rom[0x28U] = 0x12U;
    rom[0x29U] = 0x34U;
    rom[0x2AU] = 0x56U;
    rom[0x2BU] = 0x78U;
    rom[0x3EU] = 0x60U; // cmd table offset
    rom[0x40U] = 0x70U; // data table offset
    return rom;
}

} // namespace

TEST(EllesmereTest, DiscoversGpuBehindRootBridge00032)
{
    using namespace gpu::amd::ellesmere;
    FakePciIo::reset();
    seedEllesmereBehindBridge();

    EllesmereDeviceInfo found[4] {};
    ASSERT_EQ(probeAllEllesmerePci<FakePciIo>(found, 4U), 1U);
    EXPECT_EQ(found[0].bus, 1U);
    EXPECT_EQ(found[0].device, 0U);
    EXPECT_EQ(found[0].function, 0U);
    EXPECT_EQ(found[0].vendorId, kAmdVendorId);
    EXPECT_EQ(found[0].deviceId, kEllesmereDeviceId);
    EXPECT_EQ(found[0].bar0VramPhys, 0xC0000000ULL);
    EXPECT_EQ(found[0].bar2DoorbellPhys, 0xD0000000ULL);
    EXPECT_EQ(found[0].bar5MmioPhys, 0xFBE00000ULL);
    EXPECT_EQ(found[0].irqLine, 49U);

    EXPECT_TRUE(enableEllesmerePci<FakePciIo>(found[0]));
    const uint32_t cmdStat = victorios::hal::PciConfigSpace<FakePciIo>::readConfig32(1U, 0U, 0U, kPciRegCommandStatus);
    EXPECT_EQ(cmdStat & kPciCmdMemAndBusMaster, kPciCmdMemAndBusMaster);
    EXPECT_EQ(cmdStat & 0xFFFF0000U, 0U);
}

TEST(EllesmereTest, ParsesValidAndMalformedAtomBiosAndPreservesGop)
{
    using namespace gpu::amd::ellesmere;
    const auto validRom = makeValidAtomBiosRom();
    AtomBiosSummary summary {};
    ASSERT_TRUE(parseAtomBiosRom(victorios::types::Span<const uint8_t>(validRom.data(), validRom.size()), summary));
    EXPECT_TRUE(summary.valid);
    EXPECT_EQ(summary.cmdTableOffset, 0x0060U);
    EXPECT_EQ(summary.dataTableOffset, 0x0070U);

    auto badMagic = validRom;
    badMagic[0]   = 0x00U;
    EXPECT_FALSE(parseAtomBiosRom(victorios::types::Span<const uint8_t>(badMagic.data(), badMagic.size()), summary));

    auto badOffset  = validRom;
    badOffset[0x3E] = 0xFFU;
    badOffset[0x3F] = 0x00U;
    EXPECT_FALSE(parseAtomBiosRom(victorios::types::Span<const uint8_t>(badOffset.data(), badOffset.size()), summary));

    GopScanoutInfo gop {};
    GopScanoutInfo req {};
    req.vramOffset  = 0ULL;
    req.width       = 1920U;
    req.height      = 1080U;
    req.pitchPixels = 1920U;
    ASSERT_TRUE(validateGopScanout(req, kBar0VramBytes, gop));
    EXPECT_TRUE(gop.active);
    EXPECT_EQ(gop.byteLength, 1920ULL * 1080ULL * 4ULL);
    req.vramOffset = kBar0VramBytes - 4096ULL;
    EXPECT_FALSE(validateGopScanout(req, kBar0VramBytes, gop));
}

TEST(EllesmereTest, EnforcesGpuVmPteCarveOutDisjointnessAndSmcIndirect)
{
    using namespace gpu::amd::ellesmere;
    FakeMmio::reset();

    EXPECT_TRUE(isValidMmioOffset(kRegSrbmStatus));
    EXPECT_FALSE(isValidMmioOffset(kRegSrbmStatus + 1U));
    EXPECT_FALSE(isValidMmioOffset(kBar5MmioBytes));

    uint64_t pte = 0ULL;
    ASSERT_TRUE(encodeGpuVmPte(0x0000000100002000ULL, kPteValid | kPteSystem | kPteReadable | kPteWritable, pte));
    EXPECT_EQ(pte & kPtePhysMask, 0x0000000100002000ULL);
    EXPECT_FALSE(encodeGpuVmPte(0x0000000000001234ULL, kPteValid, pte));

    VramCarveOutAllocator alloc;
    ASSERT_TRUE(alloc.configure(kBar0VramBytes, 0x00800000ULL, 0x00200000ULL));
    EXPECT_EQ(alloc.generalBase(), 0x00A00000ULL);
    uint64_t first  = 0ULL;
    uint64_t second = 0ULL;
    ASSERT_TRUE(alloc.allocate(5000ULL, first));
    ASSERT_TRUE(alloc.allocate(4096ULL, second));
    EXPECT_EQ(first, 0x00A00000ULL);
    EXPECT_EQ(second, 0x00A02000ULL);
    EXPECT_FALSE(alloc.allocate(kBar0VramBytes, first));

    ASSERT_TRUE(writeSmcIndirect<FakeMmio>(0x1000U, 0x0040U, 0xCAFEBABEU));
    uint32_t readback = 0U;
    ASSERT_TRUE(readSmcIndirect<FakeMmio>(0x1000U, 0x0040U, readback));
    EXPECT_EQ(readback, 0xCAFEBABEU);
    EXPECT_FALSE(writeSmcIndirect<FakeMmio>(0x1000U, 0x0041U, 1U));
}

TEST(EllesmereTest, WrapsPm4RingWithNopAndTracksMonotonicFences)
{
    using namespace gpu::amd::ellesmere;
    EllesmereCommandRing ring;
    ring.reset();
    const uint32_t bigPayload[10] { 1U, 2U, 3U, 4U, 5U, 6U, 7U, 8U, 9U, 10U };
    for (int i = 0; i < 5; ++i)
        ASSERT_TRUE(ring.appendPacket(kPkt3SetShReg, victorios::types::Span<const uint32_t>(bigPayload, 10U)));
    EXPECT_EQ(ring.writePointer(), 55U);
    uint64_t fence1 = 0ULL;
    ASSERT_TRUE(ring.emitFence(fence1));
    EXPECT_EQ(fence1, 1ULL);
    ring.retireTo(fence1);
    EXPECT_EQ(ring.completedFence(), 1ULL);
    // Next 11-dword packet cannot fit in the 6 remaining tail slots and wraps with NOPs.
    ASSERT_TRUE(ring.appendPacket(kPkt3SetShReg, victorios::types::Span<const uint32_t>(bigPayload, 10U)));
    EXPECT_EQ((ring.dwordAt(58U) >> 8U) & 0xFFU, kPkt3Nop);
    EXPECT_EQ(ring.writePointer(), 11U);
}

TEST(EllesmereTest, ProgramsDce11PrimarySurfaceAndExportsFramebuffer)
{
    using namespace gpu::amd::ellesmere;
    FakeMmio::reset();
    // Program MC_VM_FB_LOCATION FB_BASE = 0xF400 -> 0x00F400000000.
    FakeMmio::regs[kRegMcVmFbLocation] = 0x0000F400U;

    DisplayModeConfig mode {};
    mode.width             = 1280U;
    mode.height            = 720U;
    mode.pitchPixels       = 1280U;
    mode.vramSurfaceOffset = 0x10000ULL;
    mode.pipe              = 3U;

    const uint32_t p3 = dce11PipeByteOffset(3U);
    EXPECT_EQ(p3, 0x9800U);
    EXPECT_EQ(dce11PipeByteOffset(6U), 0xFFFFFFFFU);

    ASSERT_TRUE(programDce11PrimarySurface<FakeMmio>(0x1000U, mode, kBar0VramBytes));
    ASSERT_GE(FakeMmio::writes.size(), 16U);
    EXPECT_EQ(FakeMmio::writes.front().first, kRegDceMasterLock + p3);
    EXPECT_EQ(FakeMmio::writes.front().second, 1U);
    EXPECT_EQ(FakeMmio::writes[1].first, kRegDceGrphUpdate + p3);
    EXPECT_EQ(FakeMmio::writes[2].first, kRegDceFormat + p3);
    EXPECT_EQ(FakeMmio::writes[2].second, 0x00000002U);
    // High address MUST be written before low address.
    EXPECT_EQ(FakeMmio::writes[4].first, kRegDceSurfHigh + p3);
    EXPECT_EQ(FakeMmio::writes[4].second, 0x000000F4U);
    EXPECT_EQ(FakeMmio::writes[5].first, kRegDceSurfLow + p3);
    EXPECT_EQ(FakeMmio::writes[5].second, 0x00010000U);
    EXPECT_EQ(FakeMmio::writes[6].first, kRegDcePitch + p3);
    EXPECT_EQ(FakeMmio::writes[11].first, kRegDceXEnd + p3);
    EXPECT_EQ(FakeMmio::writes[12].first, kRegDceYEnd + p3);
    EXPECT_EQ(FakeMmio::writes[13].first, kRegDceGrphEnable + p3);
    EXPECT_EQ(FakeMmio::writes.back().first, kRegDceMasterLock + p3);
    EXPECT_EQ(FakeMmio::writes.back().second, 0U);

    std::vector<uint8_t> backing(0x400000U, 0U);
    victorios::hal::FramebufferSurface fb {};
    ASSERT_TRUE(exportFramebufferSurface(backing.data(), mode, backing.size(), fb));
    EXPECT_EQ(fb.width, 1280U);
    EXPECT_EQ(fb.height, 720U);
    EXPECT_EQ(fb.pitchPixels, 1280U);

    DisplayModeConfig unaligned = mode;
    unaligned.pitchPixels       = 1282U;
    EXPECT_FALSE(validateDisplayMode(unaligned, kBar0VramBytes));
    DisplayModeConfig badOff = mode;
    badOff.vramSurfaceOffset = 0x10080ULL;
    EXPECT_FALSE(validateDisplayMode(badOff, kBar0VramBytes));
    DisplayModeConfig badPipe = mode;
    badPipe.pipe              = 6U;
    EXPECT_FALSE(validateDisplayMode(badPipe, kBar0VramBytes));
}

TEST(EllesmereTest, ProbesActiveDce11PipeAndFlipsPrimarySurface)
{
    using namespace gpu::amd::ellesmere;
    FakeMmio::reset();
    FakePciIo::reset();
    seedEllesmereBehindBridge();

    const uint32_t p2                      = dce11PipeByteOffset(2U);
    FakeMmio::regs[kRegMcVmFbLocation]     = 0x0000F400U;
    FakeMmio::regs[kRegCrtcControl + p2]   = 1U;
    FakeMmio::regs[kRegDceGrphEnable + p2] = 1U;
    FakeMmio::regs[kRegCrtcStatus + p2]    = 1U;
    FakeMmio::regs[kRegDcHpdIntStatus]     = 1U << 16U;
    FakeMmio::regs[kRegDceSurfHigh + p2]   = 0x000000F4U;
    FakeMmio::regs[kRegDceSurfLow + p2]    = 0x00020000U;
    FakeMmio::regs[kRegDceXStart + p2]     = 0U;
    FakeMmio::regs[kRegDceYStart + p2]     = 0U;
    FakeMmio::regs[kRegDceXEnd + p2]       = 1920U;
    FakeMmio::regs[kRegDceYEnd + p2]       = 1080U;
    FakeMmio::regs[kRegDcePitch + p2]      = 1920U;
    FakeMmio::regs[kRegDceFormat + p2]     = 0x00000002U;

    EllesmereDeviceInfo info {};
    ASSERT_TRUE(probeEllesmerePci<FakePciIo>(1U, 0U, 0U, info));
    EllesmereDriver<FakeMmio, 4U> drv;
    Dce11ScanoutState scanout {};
    EXPECT_EQ(drv.probeActiveDisplayPipe(scanout), EllesmereStatus::NotReady);
    EXPECT_EQ(drv.flipDisplaySurface(2U, 0x40000ULL), EllesmereStatus::NotReady);

    ASSERT_EQ(drv.initialize(0x2000U, info, 0x00800000ULL, 0x00200000ULL), EllesmereStatus::Ok);
    ASSERT_EQ(drv.probeActiveDisplayPipe(scanout), EllesmereStatus::Ok);
    EXPECT_EQ(scanout.pipe, 2U);
    EXPECT_TRUE(scanout.crtcEnabled);
    EXPECT_TRUE(scanout.grphEnabled);
    EXPECT_TRUE(scanout.vblankActive);
    EXPECT_TRUE(scanout.hpdSense);
    EXPECT_EQ(scanout.mcFbBase, 0x00F400000000ULL);
    EXPECT_EQ(scanout.vramSurfaceOffset, 0x00020000ULL);
    EXPECT_EQ(scanout.width, 1920U);
    EXPECT_EQ(scanout.height, 1080U);
    EXPECT_EQ(scanout.pitchPixels, 1920U);

    EXPECT_EQ(drv.flipDisplaySurface(6U, 0x40000ULL), EllesmereStatus::InvalidArgument);
    EXPECT_EQ(drv.flipDisplaySurface(2U, 0x40004ULL), EllesmereStatus::InvalidArgument);

    FakeMmio::writes.clear();
    FakeMmio::dcePendingReg   = kRegDceGrphUpdate + p2;
    FakeMmio::dcePendingPolls = 2U;
    EXPECT_EQ(drv.flipDisplaySurface(2U, 0x00040000ULL), EllesmereStatus::Ok);
    ASSERT_EQ(FakeMmio::writes.size(), 4U);
    EXPECT_EQ(FakeMmio::writes[0].first, kRegDceGrphUpdate + p2);
    EXPECT_EQ(FakeMmio::writes[1].first, kRegDceSurfHigh + p2);
    EXPECT_EQ(FakeMmio::writes[1].second, 0x000000F4U);
    EXPECT_EQ(FakeMmio::writes[2].first, kRegDceSurfLow + p2);
    EXPECT_EQ(FakeMmio::writes[2].second, 0x00040000U);
    EXPECT_EQ(FakeMmio::writes[3].first, kRegDceGrphUpdate + p2);

    FakeMmio::dcePendingPolls = 10U;
    EXPECT_EQ(drv.flipDisplaySurface(2U, 0x00040000ULL), EllesmereStatus::Timeout);
}

TEST(EllesmereTest, BridgesOpenClTopologyRejectsStaleHandlesAndResetsBounded)
{
    using namespace gpu::amd::ellesmere;
    FakeMmio::reset();
    FakePciIo::reset();
    seedEllesmereBehindBridge();

    EllesmereDeviceInfo info {};
    ASSERT_TRUE(probeEllesmerePci<FakePciIo>(1U, 0U, 0U, info));

    EllesmereDriver<FakeMmio, 4U> drv;
    ASSERT_EQ(drv.initialize(0x2000U, info, 0x00800000ULL, 0x00200000ULL), EllesmereStatus::Ok);
    const auto topo = drv.openClBridge().topology();
    static_assert(sizeof(topo) == 24U);
    EXPECT_EQ(topo.type, kAmdTopologyTypePcie);
    EXPECT_EQ(topo.bus, 1U);
    EXPECT_EQ(topo.device, 0U);
    EXPECT_EQ(topo.function, 0U);

    uint64_t handle = 0ULL;
    ASSERT_TRUE(drv.openClBridge().registerBuffer(0x00A00000ULL, handle));
    OpenClDispatchDesc desc {};
    desc.shaderGpuVa     = 0x00004000ULL;
    desc.gridX           = 4U;
    desc.groupX          = 64U;
    desc.boundHandles[0] = handle;
    desc.boundCount      = 1U;
    uint64_t fence       = 0ULL;
    // Unbound MEC queue must fail closed instead of reporting false submission success.
    EXPECT_EQ(drv.submitComputeDispatch(desc, fence), EllesmereStatus::NotReady);
    EXPECT_FALSE(drv.openClBridge().submitDispatch<FakeMmio>(desc, drv.mecRing(), 0x2000U, 0x3000U, fence));

    alignas(256) uint32_t hwRing[kCommandRingDwords] {};
    alignas(8) uint64_t hwFence = 0ULL;
    MecQueueBacking backing {};
    backing.ringVirt     = hwRing;
    backing.ringGpuAddr  = 0x00A00000ULL;
    backing.fenceVirt    = &hwFence;
    backing.fenceGpuAddr = 0x00A00200ULL;
    backing.doorbellVirt = 0x3000U;
    FakeMmio::writes.clear();
    ASSERT_EQ(drv.configureMecQueue(backing), EllesmereStatus::Ok);
    ASSERT_EQ(FakeMmio::writes.size(), 9U);
    EXPECT_EQ(FakeMmio::writes[0].first, kRegSrbmGfxCntl);
    EXPECT_EQ(FakeMmio::writes[1].first, kRegCpHqdActive);
    EXPECT_EQ(FakeMmio::writes[1].second, 0U);
    EXPECT_EQ(FakeMmio::writes[2].first, kRegCpHqdPqBase);
    EXPECT_EQ(FakeMmio::writes[2].second, 0x0000A000U);
    EXPECT_EQ(FakeMmio::writes[3].first, kRegCpHqdPqBaseHi);
    EXPECT_EQ(FakeMmio::writes[4].first, kRegCpHqdPqRptr);
    EXPECT_EQ(FakeMmio::writes[5].first, kRegCpHqdPqWptr);
    EXPECT_EQ(FakeMmio::writes[6].first, kRegCpHqdPqControl);
    EXPECT_EQ(FakeMmio::writes[7].first, kRegCpHqdPqDoorbellControl);
    EXPECT_EQ(FakeMmio::writes[8].first, kRegCpHqdActive);
    EXPECT_EQ(FakeMmio::writes[8].second, 1U);

    FakeMmio::writes.clear();
    ASSERT_EQ(drv.submitComputeDispatch(desc, fence), EllesmereStatus::Ok);
    EXPECT_EQ(fence, 1ULL);
    EXPECT_EQ((hwRing[0] >> 8U) & 0xFFU, kPkt3SetShReg);
    EXPECT_EQ(hwRing[1], 0x020CU);
    EXPECT_EQ((hwRing[4] >> 8U) & 0xFFU, kPkt3DispatchDirect);
    EXPECT_EQ(hwRing[8], 1U);
    EXPECT_EQ((hwRing[9] >> 8U) & 0xFFU, kPkt3ReleaseMem);
    EXPECT_EQ(hwRing[12], 0x00A00200U);
    EXPECT_EQ(hwRing[14], 1U);
    ASSERT_EQ(FakeMmio::writes.size(), 2U);
    EXPECT_EQ(FakeMmio::writes[0].first, kRegCpHqdPqWptr);
    EXPECT_EQ(FakeMmio::writes[1].first, kMecDoorbellDwordOffset * sizeof(uint32_t));
    EXPECT_EQ(drv.waitComputeFence(fence), EllesmereStatus::Timeout);
    // In-flight buffer release must be rejected before fence retirement.
    EXPECT_FALSE(drv.openClBridge().releaseBuffer(handle));

    // Bogus UINT64_MAX fence must be ignored fail-closed.
    hwFence = UINT64_MAX;
    EXPECT_EQ(drv.waitComputeFence(fence), EllesmereStatus::Timeout);

    // Simulate GPU writeback completing fence 1.
    hwFence = 1ULL;
    EXPECT_EQ(drv.waitComputeFence(fence), EllesmereStatus::Ok);

    ASSERT_TRUE(drv.openClBridge().releaseBuffer(handle));
    EXPECT_EQ(drv.submitComputeDispatch(desc, fence), EllesmereStatus::InvalidArgument);

    FakeMmio::srbmBusyPolls = 2U;
    EXPECT_EQ(drv.softResetEngines(), EllesmereStatus::Ok);
    EXPECT_FALSE(drv.isMecConfigured());
    FakeMmio::srbmBusyPolls = 10U;
    EXPECT_EQ(drv.softResetEngines(), EllesmereStatus::Timeout);
}
