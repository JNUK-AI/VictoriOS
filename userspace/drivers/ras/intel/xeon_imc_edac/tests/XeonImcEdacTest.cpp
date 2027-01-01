#include "ras/intel/xeon_imc_edac/XeonImcEdacDriver.hpp"

#include <gtest/gtest.h>
#include <unordered_map>

namespace {

using namespace ras::intel::xeon_imc_edac;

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

struct MockEcamMmio {
    static inline std::unordered_map<uint32_t, uint32_t> regs {};

    static void reset()
    {
        regs.clear();
    }

    static uint32_t read32(uintptr_t, uint32_t offset) noexcept
    {
        const auto it = regs.find(offset);
        return (it != regs.end()) ? it->second : 0U;
    }

    static void write32(uintptr_t, uint32_t offset, uint32_t value) noexcept
    {
        // Emulate CORRERRCNT mixed attributes: RW1C on overflow bits 15 and 31, RW on counts.
        const uint32_t prev = regs[offset];
        const uint32_t ovf  = (prev & kCorrErrCntClearMask) & ~(value & kCorrErrCntClearMask);
        const uint32_t cnt  = value & ~kCorrErrCntClearMask;
        regs[offset]        = ovf | cnt;
    }
};

} // namespace

TEST(XeonImcEdacTest, DecodesTadCorrErrorsAndThermalStatus)
{
    EXPECT_FALSE(isSupportedImcId(kIntelVendorId, kMc0TaDeviceId));
    EXPECT_FALSE(isSupportedImcId(kIntelVendorId, kMc1TaDeviceId));
    EXPECT_TRUE(isSupportedImcId(kIntelVendorId, kMc0Ch0ErrDeviceId));
    EXPECT_TRUE(isSupportedImcId(kIntelVendorId, kMc1Ch1ErrDeviceId));
    EXPECT_FALSE(isSupportedImcId(0x1022U, kMc0Ch0ErrDeviceId));

    uint8_t ch = 0U;
    ASSERT_TRUE(decodeTadChannel(0x18U, 0x000000C0ULL, ch)); // 4-way, line 3 -> ch 3
    EXPECT_EQ(ch, 3U);

    uint16_t evenCnt = 0U;
    uint16_t oddCnt  = 0U;
    bool ovf         = false;
    decodeCorrErrCnt(0x80050003U, evenCnt, oddCnt, ovf);
    EXPECT_EQ(evenCnt, 3U);
    EXPECT_EQ(oddCnt, 5U);
    EXPECT_TRUE(ovf);

    uint8_t tempC  = 0U;
    bool overTemp  = false;
    bool throttled = false;
    decodeDimmTempStatus(0x00030052U, tempC, overTemp, throttled);
    EXPECT_EQ(tempC, 82U);
    EXPECT_TRUE(overTemp);
    EXPECT_TRUE(throttled);
}

TEST(XeonImcEdacTest, ProbesMc1Ch1ReadsReportAndClearsCounters)
{
    MockPciIo::reset();
    MockPciIo::set(0xFFU, 0x17U, 3U, 0x00U, (static_cast<uint32_t>(kMc1Ch1ErrDeviceId) << 16U) | kIntelVendorId);

    ImcChannelInfo info {};
    ASSERT_TRUE(probeImcChannelPci<MockPciIo>(0xFFU, 0x17U, 3U, info));
    EXPECT_EQ(info.mc, 1U);
    EXPECT_EQ(info.channel, 1U);
    EXPECT_EQ(info.deviceId, kMc1Ch1ErrDeviceId);

    MockEcamMmio::reset();
    const victorios::hal::McfgSegment seg { 0xE0000000ULL, 0U, 0U, 0xFFU };
    const uint32_t chBase                         = (0xFFU << 20U) | (0x17U << 15U) | (3U << 12U);
    MockEcamMmio::regs[chBase + kRegCorrErrCnt0]  = 0x80020007U;
    MockEcamMmio::regs[chBase + kRegDimmTempStat] = 0x0001004BU;

    XeonImcEdacDriver<MockEcamMmio> drv;
    ASSERT_EQ(drv.initialize(seg, 0x1000U), ImcEdacStatus::Ok);
    ImcFaultReport report {};
    ASSERT_EQ(drv.readChannelReport(info, report), ImcEdacStatus::Ok);
    EXPECT_EQ(report.mc, 1U);
    EXPECT_EQ(report.channel, 1U);
    EXPECT_EQ(report.evenCorrErrors, 7U);
    EXPECT_EQ(report.oddCorrErrors, 2U);
    EXPECT_TRUE(report.overflow);
    EXPECT_EQ(report.tempCelsius, 75U);
    EXPECT_TRUE(report.overTemp);
    EXPECT_FALSE(report.throttled);

    ASSERT_EQ(drv.clearChannelCounters(info), ImcEdacStatus::Ok);
    EXPECT_EQ(MockEcamMmio::regs[chBase + kRegCorrErrCnt0], 0U);
}
