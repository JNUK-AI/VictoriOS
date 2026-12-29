#include "ras/intel/xeon_pcu_ras/XeonPcuRasDriver.hpp"

#include <gtest/gtest.h>
#include <unordered_map>

namespace {

using namespace ras::intel::xeon_pcu_ras;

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
        regs[offset] &= ~value;
    }
};

} // namespace

TEST(XeonPcuRasTest, ProbesPcuDecodesFaultsAndClearsStickyLog)
{
    MockPciIo::reset();
    MockPciIo::set(0xFFU, 0x1EU, 0U, 0x00U, (static_cast<uint32_t>(kPcu0DeviceId) << 16U) | kIntelVendorId);
    MockPciIo::set(0xFFU, 0x1FU, 2U, 0x00U, (static_cast<uint32_t>(kPcu6DeviceId) << 16U) | kIntelVendorId);

    XeonPcuDeviceInfo info {};
    ASSERT_TRUE(probePcuPci<MockPciIo>(0xFFU, 0x1EU, 0U, info));
    EXPECT_EQ(info.deviceId, kPcu0DeviceId);
    ASSERT_TRUE(probePcuPci<MockPciIo>(0xFFU, 0x1FU, 2U, info));
    EXPECT_EQ(info.deviceId, kPcu6DeviceId);
    EXPECT_FALSE(isSupportedPcuId(0x1022U, kPcu0DeviceId));

    MockEcamMmio::reset();
    const victorios::hal::McfgSegment seg { 0xE0000000ULL, 0U, 0U, 0xFFU };
    const uint32_t pcu0Base                           = (0xFFU << 20U) | (0x1EU << 15U);
    const uint32_t pcu2Base                           = (0xFFU << 20U) | (0x1EU << 15U) | (2U << 12U);
    MockEcamMmio::regs[pcu2Base + kRegMcaErrSrcLog]   = (1U << 31U) | (1U << 27U);
    MockEcamMmio::regs[pcu0Base + kRegPkgThermStatus] = 0x0000000DU; // THERMTRIP + VR_HOT + pkg over-temp
    MockEcamMmio::regs[pcu0Base + kRegPkgPowerStatus] = 0x00000001U; // power limit clipped

    XeonPcuRasDriver<MockEcamMmio> drv;
    ASSERT_EQ(drv.initialize(seg, 0x1000U), PcuRasStatus::Ok);
    PcuFaultReport report {};
    ASSERT_EQ(drv.captureFaultReport(report), PcuRasStatus::Ok);
    EXPECT_TRUE(report.resetCause.caterr);
    EXPECT_TRUE(report.resetCause.internalMcerr);
    EXPECT_TRUE(report.resetCause.anyLatched);
    EXPECT_FALSE(report.resetCause.externalIerr);
    EXPECT_TRUE(report.thermalPower.thermTrip);
    EXPECT_FALSE(report.thermalPower.procHot);
    EXPECT_TRUE(report.thermalPower.vrHot);
    EXPECT_TRUE(report.thermalPower.packageOverTemp);
    EXPECT_TRUE(report.thermalPower.powerLimitClipped);

    ASSERT_EQ(drv.clearErrSrcLog(report.rawErrSrcLog), PcuRasStatus::Ok);
    EXPECT_EQ(MockEcamMmio::regs[pcu2Base + kRegMcaErrSrcLog], 0U);
}
