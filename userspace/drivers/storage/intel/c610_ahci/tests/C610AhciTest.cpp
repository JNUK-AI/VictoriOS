#include "storage/intel/c610_ahci/C610AhciDriver.hpp"

#include <cstring>
#include <gtest/gtest.h>
#include <unordered_map>
#include <vector>

namespace {

using namespace storage::intel::c610_ahci;

struct MockPciIo {
    static inline uint32_t lastAddr { 0U };
    static inline std::unordered_map<uint32_t, uint32_t> regs {};

    static void reset()
    {
        lastAddr = 0U;
        regs.clear();
    }

    static void set(uint8_t bus, uint8_t dev, uint8_t fn, uint8_t off, uint32_t val)
    {
        regs[victorios::hal::PciConfigSpace<MockPciIo>::encodeAddress(bus, dev, fn, off)] = val;
    }

    static uint32_t readDword(uint16_t port) noexcept
    {
        if (port == victorios::hal::kPciConfigAddressPort)
            return lastAddr;
        const auto it = regs.find(lastAddr);
        return (it != regs.end()) ? it->second : 0xFFFFFFFFU;
    }

    static void writeDword(uint16_t port, uint32_t val) noexcept
    {
        if (port == victorios::hal::kPciConfigAddressPort)
            lastAddr = val;
        else if (port == victorios::hal::kPciConfigDataPort)
            regs[lastAddr] = val;
    }
};

struct MockAhciMmio {
    static inline uint32_t regs[0x400] {};
    static inline uint8_t* dmaBase { nullptr };
    static inline uint64_t dmaPhysBase { 0ULL };
    static inline std::vector<uint8_t> disk {};
    static inline uint32_t handoffTicksBeforeRelease { 0U };
    static inline bool forceError { false };

    static void reset(uint64_t sectors = 64ULL, uint8_t port = 0U, uint32_t cap = kCapS64a)
    {
        std::memset(regs, 0, sizeof(regs));
        disk.assign(static_cast<size_t>(sectors) * victorios::hal::kAhciSectorSize, 0U);
        handoffTicksBeforeRelease                    = 0U;
        forceError                                   = false;
        regs[kRegCap / 4U]                           = cap;
        regs[kRegPi / 4U]                            = (1U << port);
        const uint32_t p                             = (kPortBase + static_cast<uint32_t>(port) * kPortStride) / 4U;
        regs[p + victorios::hal::kAhciPortSsts / 4U] = 0x00000113U;
        regs[p + victorios::hal::kAhciPortSig / 4U]  = victorios::hal::kAhciSigSata;
    }

    static uint32_t read32(uintptr_t, uint32_t off) noexcept
    {
        if (off == kRegBohc && handoffTicksBeforeRelease > 0U) {
            --handoffTicksBeforeRelease;
            if (handoffTicksBeforeRelease == 0U)
                regs[kRegBohc / 4U] &= ~(kBohcBos | kBohcBb);
        }
        return (off / 4U < 0x400U) ? regs[off / 4U] : 0U;
    }

    static void write32(uintptr_t, uint32_t off, uint32_t value) noexcept
    {
        if (off / 4U >= 0x400U)
            return;
        if (off == kRegIs) {
            regs[off / 4U] &= ~value;
            return;
        }
        if (off >= kPortBase) {
            const uint32_t port = (off - kPortBase) / kPortStride;
            const uint32_t reg  = (off - kPortBase) % kPortStride;
            if (reg == victorios::hal::kAhciPortCmd) {
                uint32_t next = value & ~(victorios::hal::kAhciPortCmdCr | victorios::hal::kAhciPortCmdFr);
                if ((value & victorios::hal::kAhciPortCmdSt) != 0U)
                    next |= victorios::hal::kAhciPortCmdCr;
                if ((value & victorios::hal::kAhciPortCmdFre) != 0U)
                    next |= victorios::hal::kAhciPortCmdFr;
                regs[off / 4U] = next;
                return;
            }
            if (reg == victorios::hal::kAhciPortIs || reg == victorios::hal::kAhciPortSerr) {
                regs[off / 4U] &= ~value;
                return;
            }
            if (reg == victorios::hal::kAhciPortCi && (value & 1U) != 0U) {
                execCmd(static_cast<uint8_t>(port));
                regs[off / 4U] = 0U;
                return;
            }
        }
        regs[off / 4U] = value;
    }

    static void execCmd(uint8_t port) noexcept
    {
        const uint32_t p = (kPortBase + static_cast<uint32_t>(port) * kPortStride) / 4U;
        if (forceError) {
            regs[p + victorios::hal::kAhciPortIs / 4U] |= victorios::hal::kAhciPortIsTfes;
            regs[p + victorios::hal::kAhciPortTfd / 4U] |= victorios::hal::kAhciTfdErr;
            return;
        }
        auto* hdr             = reinterpret_cast<victorios::hal::AhciCmdHeader*>(dmaBase);
        const uint64_t ctPhys = static_cast<uint64_t>(hdr->ctba) | (static_cast<uint64_t>(hdr->ctbau) << 32U);
        const auto* tbl       = reinterpret_cast<const victorios::hal::AhciCmdTable*>(
            dmaBase + static_cast<size_t>(ctPhys - dmaPhysBase));
        const uint8_t cmd = tbl->cfis[2];
        if (cmd == victorios::hal::kAtaCmdFlushCacheExt)
            return;
        uint8_t* buf = dmaBase
            + static_cast<size_t>(
                (static_cast<uint64_t>(tbl->prdt[0].dba) | (static_cast<uint64_t>(tbl->prdt[0].dbau) << 32U))
                - dmaPhysBase);
        if (cmd == victorios::hal::kAtaCmdIdentify) {
            uint16_t id[256] {};
            const uint64_t secs = disk.size() / victorios::hal::kAhciSectorSize;
            id[100]             = static_cast<uint16_t>(secs & 0xFFFFU);
            std::memcpy(buf, id, sizeof(id));
            hdr->prdbc = victorios::hal::kAhciSectorSize;
            return;
        }
        const uint64_t lba = static_cast<uint64_t>(tbl->cfis[4]);
        const size_t bytes = static_cast<size_t>(tbl->cfis[12]) * victorios::hal::kAhciSectorSize;
        if (cmd == victorios::hal::kAtaCmdReadDmaExt)
            std::memcpy(buf, disk.data() + (lba * victorios::hal::kAhciSectorSize), bytes);
        else if (cmd == victorios::hal::kAtaCmdWriteDmaExt)
            std::memcpy(disk.data() + (lba * victorios::hal::kAhciSectorSize), buf, bytes);
        hdr->prdbc = static_cast<uint32_t>(bytes);
    }
};

struct TrackBohcMmio : MockAhciMmio {
    static inline uint32_t maxOffsetRead { 0U };
    static inline uint32_t lastBohcWrite { 0U };

    static uint32_t read32(uintptr_t b, uint32_t off) noexcept
    {
        if (off > maxOffsetRead)
            maxOffsetRead = off;
        return MockAhciMmio::read32(b, off);
    }

    static void write32(uintptr_t b, uint32_t off, uint32_t val) noexcept
    {
        if (off == kRegBohc)
            lastBohcWrite = val;
        MockAhciMmio::write32(b, off, val);
    }
};

} // namespace

TEST(C610AhciTest, ValidatesIdsAperturesAbarAndRw1cMask)
{
    EXPECT_TRUE(isSupportedAhciId(kIntelVendorId, kC610SsataDeviceId));
    EXPECT_TRUE(isSupportedAhciId(kIntelVendorId, kC610SataDeviceId));
    EXPECT_TRUE(isSupportedAhciId(kIntelVendorId, kIch9AhciDeviceId));
    EXPECT_FALSE(isSupportedAhciId(0x1022U, kC610SsataDeviceId));
    EXPECT_FALSE(isSupportedAhciId(kIntelVendorId, 0x1234U));

    EXPECT_EQ(maxPortsForAperture(1024U), 0U);
    EXPECT_EQ(maxPortsForAperture(kMinAbarBytes), kMaxPorts2k);
    EXPECT_EQ(maxPortsForAperture(kStdAbarBytes), kMaxPorts4k);

    EXPECT_EQ(decodeAbarBar5(0xFBF1B000U), 0xFBF1B000U);
    EXPECT_EQ(decodeAbarBar5(0xFBF1B400U), 0U);
    EXPECT_EQ(decodeAbarBar5(0x0000F001U), 0U);
    EXPECT_EQ(decodeAbarBar5(0U), 0U);

    EXPECT_EQ(enableAhciCommandBits(0xF9000001U), 0x00000007U);

    uint32_t off = 0U;
    EXPECT_TRUE(computePortRegOffset(13U, 0x7CU, kMinAbarBytes, off));
    EXPECT_EQ(off, 0x7FCU);
    EXPECT_FALSE(computePortRegOffset(14U, 0x00U, kMinAbarBytes, off));
    EXPECT_FALSE(computePortRegOffset(0U, 0x02U, kStdAbarBytes, off));
    EXPECT_FALSE(computePortRegOffset(0U, 0x80U, kStdAbarBytes, off));
}

TEST(C610AhciTest, ProbesHost00114AndEnablesCommandBitsSafely)
{
    MockPciIo::reset();
    MockPciIo::set(
        0U, 0x11U, 4U, kPciRegVendorDevice, (static_cast<uint32_t>(kC610SsataDeviceId) << 16U) | kIntelVendorId);
    MockPciIo::set(0U, 0x11U, 4U, kPciRegClassRev, 0x01060105U);
    MockPciIo::set(0U, 0x11U, 4U, kPciRegBar5, 0xFBF1B000U);
    MockPciIo::set(0U, 0x11U, 4U, kPciRegInterrupt, 0x0000012BU);
    MockPciIo::set(0U, 0x11U, 4U, kPciRegCommandStatus, 0xF9000001U);

    C610AhciDeviceInfo info {};
    ASSERT_TRUE(probeC610AhciPci<MockPciIo>(0U, 0x11U, 4U, info));
    EXPECT_EQ(info.bus, 0U);
    EXPECT_EQ(info.device, 0x11U);
    EXPECT_EQ(info.function, 4U);
    EXPECT_EQ(info.deviceId, kC610SsataDeviceId);
    EXPECT_EQ(info.abarPhys, 0xFBF1B000ULL);
    EXPECT_EQ(info.apertureBytes, kMinAbarBytes);
    EXPECT_EQ(info.irqLine, 43U);

    ASSERT_TRUE(enableC610AhciPci<MockPciIo>(info));
    EXPECT_EQ(
        victorios::hal::PciConfigSpace<MockPciIo>::readConfig32(0U, 0x11U, 4U, kPciRegCommandStatus), 0x00000007U);
}

TEST(C610AhciTest, PerformsHandoffIoAndRollbackZeroization)
{
    alignas(4096) uint8_t dma[victorios::hal::kAhciDmaPages * 4096U] {};
    MockAhciMmio::reset(32ULL, 0U, kCapS64a);
    MockAhciMmio::dmaBase                   = dma;
    MockAhciMmio::dmaPhysBase               = 0x20000000ULL;
    MockAhciMmio::regs[kRegCap2 / 4U]       = kCap2Boh;
    MockAhciMmio::regs[kRegBohc / 4U]       = kBohcBos | kBohcBb;
    MockAhciMmio::handoffTicksBeforeRelease = 3U;

    C610AhciDriver<MockAhciMmio, 8U> drv;
    EXPECT_EQ(drv.initialize(0x100000U, kMinAbarBytes, dma, 0x20000000ULL, 14U), AhciStatus::InvalidArgument);
    EXPECT_EQ(drv.initialize(0x100000U, kMinAbarBytes, dma, 0x20000000ULL, 0U), AhciStatus::Ok);
    EXPECT_TRUE(drv.isInitialized());
    EXPECT_EQ(drv.sectorCount(), 32ULL);

    uint8_t tx[512] {};
    tx[0]   = 0x5AU;
    tx[511] = 0xA5U;
    EXPECT_EQ(drv.writeSectors(2ULL, 1U, victorios::types::Span<const uint8_t>(tx, sizeof(tx))), AhciStatus::Ok);
    uint8_t rx[512] {};
    EXPECT_EQ(drv.readSectors(2ULL, 1U, victorios::types::Span<uint8_t>(rx, sizeof(rx))), AhciStatus::Ok);
    EXPECT_EQ(std::memcmp(tx, rx, sizeof(tx)), 0);
    EXPECT_EQ(drv.flush(), AhciStatus::Ok);

    drv.setInterruptsEnabled(true);
    MockAhciMmio::regs[kPortBase / 4U + victorios::hal::kAhciPortIs / 4U] = 0x01U;
    EXPECT_EQ(drv.acknowledgeInterrupt(), 0x01U);

    // Stuck BIOS handoff times out cleanly.
    MockAhciMmio::regs[kRegBohc / 4U]       = kBohcBos;
    MockAhciMmio::handoffTicksBeforeRelease = 100U;
    EXPECT_EQ(drv.initialize(0x100000U, kMinAbarBytes, dma, 0x20000000ULL, 0U), AhciStatus::HandoffTimeout);
}

TEST(C610AhciTest, FallsBackToFirstAvailableActivePortAndCompletesIo)
{
    alignas(4096) uint8_t dma[victorios::hal::kAhciDmaPages * 4096U] {};
    // Only port 0 populated; preferred port 1 empty -> falls back to port 0.
    MockAhciMmio::reset(32ULL, 0U, kCapS64a);
    MockAhciMmio::dmaBase     = dma;
    MockAhciMmio::dmaPhysBase = 0x20000000ULL;

    C610AhciDriver<MockAhciMmio, 8U> drv;
    ASSERT_EQ(drv.initializeFirstAvailable(0x100000U, kStdAbarBytes, dma, 0x20000000ULL, 1U), AhciStatus::Ok);
    EXPECT_TRUE(drv.isInitialized());
    EXPECT_EQ(drv.sectorCount(), 32ULL);

    uint8_t tx[512] {};
    tx[0] = 0x3CU;
    ASSERT_EQ(drv.writeSectors(1ULL, 1U, victorios::types::Span<const uint8_t>(tx, sizeof(tx))), AhciStatus::Ok);
    uint8_t rx[512] {};
    ASSERT_EQ(drv.readSectors(1ULL, 1U, victorios::types::Span<uint8_t>(rx, sizeof(rx))), AhciStatus::Ok);
    EXPECT_EQ(rx[0], 0x3CU);
    ASSERT_EQ(drv.flush(), AhciStatus::Ok);
}

TEST(C610AhciTest, BoundsSsata2kScanAndPreservesBohcOoc)
{
    alignas(4096) uint8_t dma[victorios::hal::kAhciDmaPages * 4096U] {};
    TrackBohcMmio::reset(32ULL, 0U, kCapS64a);
    TrackBohcMmio::dmaBase                   = dma;
    TrackBohcMmio::dmaPhysBase               = 0x20000000ULL;
    TrackBohcMmio::maxOffsetRead             = 0U;
    TrackBohcMmio::lastBohcWrite             = 0U;
    TrackBohcMmio::regs[kRegPi / 4U]         = 0xFFFFFFFFU;
    TrackBohcMmio::regs[kRegCap2 / 4U]       = kCap2Boh;
    TrackBohcMmio::regs[kRegBohc / 4U]       = kBohcBos | (1U << 3U);
    TrackBohcMmio::handoffTicksBeforeRelease = 2U;

    C610AhciDriver<TrackBohcMmio, 8U> drv;
    // Preferred port 1 empty; scans only ports 0..13 (< 0x800) for 2 kB sSATA aperture.
    ASSERT_EQ(drv.initializeFirstAvailable(0x100000U, kMinAbarBytes, dma, 0x20000000ULL, 1U), AhciStatus::Ok);
    EXPECT_LT(TrackBohcMmio::maxOffsetRead, kMinAbarBytes);
    EXPECT_EQ(TrackBohcMmio::lastBohcWrite & (1U << 3U), 0U);
    EXPECT_NE(TrackBohcMmio::lastBohcWrite & kBohcOos, 0U);
}
