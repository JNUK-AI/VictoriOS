#include "ras/intel/xeon_iio_ras/XeonIioRasDriver.hpp"

#include <gtest/gtest.h>
#include <unordered_map>

namespace {

using namespace ras::intel::xeon_iio_ras;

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

TEST(XeonIioRasTest, Probes00052AndClassifiesGlobalAndAerFaults)
{
    MockPciIo::reset();
    MockPciIo::set(
        0U, 5U, 2U, kPciRegVendorDevice, (static_cast<uint32_t>(kXeonIioRasDeviceId) << 16U) | kIntelVendorId);
    MockPciIo::set(0U, 5U, 2U, kPciRegClassRev, (kPciClassSystemPeripheral << 8U) | 0x01U);

    XeonIioRasDeviceInfo info {};
    XeonIioRasDeviceInfo badInfo {};
    ASSERT_TRUE(probeXeonIioRasPci<MockPciIo>(0U, 5U, 2U, info));
    EXPECT_EQ(info.deviceId, kXeonIioRasDeviceId);
    EXPECT_FALSE(probeXeonIioRasPci<MockPciIo>(0U, 32U, 2U, badInfo));

    EXPECT_EQ(classifyIioRootCause(0U, 0U, 0U, 1U << 14U, 0U), IioRootCause::CompletionTimeout);
    EXPECT_EQ(classifyIioRootCause(0U, 0U, 1U, 0U, 0U), IioRootCause::VtdFault);
    EXPECT_EQ(classifyIioSeverity(1U, 0U, 0U, 0U, 1U), IioFaultSeverity::Fatal);
    EXPECT_EQ(classifyIioSeverity(0U, 0U, 0U, 0U, 1U), IioFaultSeverity::Correctable);
    EXPECT_EQ(classifyIioSeverity(0U, 0U, 0U, 0U, 0U), IioFaultSeverity::None);

    MockEcamMmio::reset();
    const victorios::hal::McfgSegment seg { 0xE0000000ULL, 0U, 0U, 7U };
    const uint32_t iioBase                        = (5U << 15U) | (2U << 12U);
    const uint32_t rpBase                         = (3U << 15U) | (2U << 12U);
    MockEcamMmio::regs[iioBase + kRegGferrst]     = 0x00000004U;
    MockEcamMmio::regs[iioBase + kRegGnerrst]     = 0x00000000U;
    MockEcamMmio::regs[iioBase + kRegVtUncErrSts] = 0x00000002U;
    MockEcamMmio::regs[rpBase + victorios::hal::kPcieRegCommandStatus]
        = static_cast<uint32_t>(victorios::hal::kPcieStatusCapList) << 16U;
    MockEcamMmio::regs[rpBase + victorios::hal::kPcieRegCapPtr] = 0x40U;
    MockEcamMmio::regs[rpBase + 0x40U]                          = (4U << 20U) | 0x0010U;
    MockEcamMmio::regs[rpBase + 0x100U]                         = 0x0001U;
    MockEcamMmio::regs[rpBase + 0x104U]                         = 1U << 5U; // Surprise link down
    MockEcamMmio::regs[rpBase + 0x134U]                         = 0x01000000U; // Error source 01:00.0

    XeonIioRasDriver<MockEcamMmio> drv;
    ASSERT_EQ(drv.initialize(seg, 0x1000U, info), IioRasStatus::Ok);
    IioFaultAttribution report {};
    const victorios::hal::PciBdf rpBdf { 0U, 0U, 3U, 2U };
    ASSERT_EQ(drv.captureAttribution(rpBdf, report), IioRasStatus::Ok);
    EXPECT_EQ(report.bus, 1U);
    EXPECT_EQ(report.device, 0U);
    EXPECT_EQ(report.function, 0U);
    EXPECT_EQ(report.severity, IioFaultSeverity::Fatal);
    EXPECT_EQ(report.rootCause, IioRootCause::LinkDown);

    ASSERT_EQ(drv.clearErrors(rpBdf, report), IioRasStatus::Ok);
    EXPECT_EQ(MockEcamMmio::regs[iioBase + kRegGferrst], 0U);
    EXPECT_EQ(MockEcamMmio::regs[rpBase + 0x104U], 0U);

    // Reject segment not covering info.bus.
    const victorios::hal::McfgSegment badSeg { 0xE0000000ULL, 0U, 2U, 7U };
    XeonIioRasDriver<MockEcamMmio> badDrv;
    EXPECT_EQ(badDrv.initialize(badSeg, 0x1000U, info), IioRasStatus::InvalidArgument);

    // Correctable-only AER error uses lower 16 bits (ERR_COR source BDF = 05:00.0).
    MockEcamMmio::reset();
    MockEcamMmio::regs[rpBase + victorios::hal::kPcieRegCommandStatus]
        = static_cast<uint32_t>(victorios::hal::kPcieStatusCapList) << 16U;
    MockEcamMmio::regs[rpBase + victorios::hal::kPcieRegCapPtr] = 0x40U;
    MockEcamMmio::regs[rpBase + 0x40U]                          = (4U << 20U) | 0x0010U;
    MockEcamMmio::regs[rpBase + 0x100U]                         = 0x0001U;
    MockEcamMmio::regs[rpBase + 0x110U]                         = 0x00000001U; // Correctable receiver error
    MockEcamMmio::regs[rpBase + 0x134U]                         = 0x00000500U; // ERR_COR = 05:00.0
    IioFaultAttribution corReport {};
    ASSERT_EQ(drv.captureAttribution(rpBdf, corReport), IioRasStatus::Ok);
    EXPECT_EQ(corReport.bus, 5U);
    EXPECT_EQ(corReport.device, 0U);
    EXPECT_EQ(corReport.function, 0U);
    EXPECT_EQ(corReport.severity, IioFaultSeverity::Correctable);
}
