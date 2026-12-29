#include "usb/generic/ehci/EhciDriver.hpp"

#include <cstring>
#include <gtest/gtest.h>
#include <unordered_map>

namespace {

using namespace usb::generic::ehci;

struct MockPciIo {
    static inline uint32_t lastAddr { 0U };
    static inline std::unordered_map<uint32_t, uint32_t> regs {};
    static inline uint32_t biosTicks { 0U };

    static void reset()
    {
        lastAddr  = 0U;
        biosTicks = 0U;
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
        if (biosTicks > 0U && ((lastAddr & 0xFCU) == 0x68U)) {
            --biosTicks;
            if (biosTicks == 0U)
                regs[lastAddr] &= ~kLegSupBiosOwned;
        }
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

struct MockEhciMmio {
    static inline std::unordered_map<uint32_t, uint32_t> regs {};
    static inline uint32_t lastPortscWrite { 0U };

    static void reset()
    {
        regs.clear();
        lastPortscWrite            = 0U;
        regs[kCapRegCapLength]     = 0x20U;
        regs[kCapRegHcsParams]     = 4U;
        regs[kCapRegHccParams]     = (0x68U << 8U) | kHcc64Bit;
        regs[0x20U + kOpRegUsbSts] = kStsHalted;
    }

    static uint32_t read32(uintptr_t, uint32_t offset) noexcept
    {
        const auto it = regs.find(offset);
        return (it != regs.end()) ? it->second : 0U;
    }

    static void write32(uintptr_t, uint32_t offset, uint32_t value) noexcept
    {
        if (offset == 0x20U + kOpRegUsbCmd && ((value & kCmdHcReset) != 0U)) {
            regs[offset] = value & ~kCmdHcReset;
            return;
        }
        if (offset == 0x20U + kOpRegUsbSts) {
            regs[offset] &= ~value;
            return;
        }
        if (offset == 0x20U + kOpRegPortBase)
            lastPortscWrite = value;
        regs[offset] = value;
    }
};

} // namespace

TEST(EhciTest, ValidatesClassBar0EecpPortscAndDma)
{
    EXPECT_TRUE(isEhciPciClass(0x0C032005U));
    EXPECT_FALSE(isEhciPciClass(0x0C033005U));
    EXPECT_EQ(decodeEhciBar0(0xFBF17000U), 0xFBF17000U);
    EXPECT_EQ(decodeEhciBar0(0xFBF17200U), 0U);
    EXPECT_EQ(decodeEhciBar0(0xFBF17001U), 0U);
    EXPECT_EQ(extractEhciEecpOffset(0x00006801U), 0x68U);
    EXPECT_EQ(extractEhciEecpOffset(0x00002001U), 0U);
    EXPECT_EQ(sanitiseEhciPortsc(0x0000102AU) & kPortscChangeMask, 0U);

    EXPECT_TRUE(isValidEhciDma(0x200000ULL, kEhciDmaBytes, 0U));
    EXPECT_FALSE(isValidEhciDma(0x200100ULL, kEhciDmaBytes, 0U));
    EXPECT_FALSE(isValidEhciDma(0x100000000ULL, kEhciDmaBytes, 0U));
    EXPECT_TRUE(isValidEhciDma(0x100000000ULL, kEhciDmaBytes, kHcc64Bit));
}

TEST(EhciTest, DiscoversDualControllersPerformsHandoffAndResetsPorts)
{
    MockPciIo::reset();
    MockPciIo::set(0U, 0x1AU, 0U, kPciRegVendorDevice, 0x8D2D8086U);
    MockPciIo::set(0U, 0x1AU, 0U, kPciRegClassRev, 0x0C032005U);
    MockPciIo::set(0U, 0x1AU, 0U, kPciRegBar0, 0xFBF17000U);
    MockPciIo::set(0U, 0x1AU, 0U, kPciRegInterrupt, 0x00000112U);
    MockPciIo::set(0U, 0x1AU, 0U, kPciRegCommandStatus, 0xF9000000U);
    MockPciIo::set(0U, 0x1AU, 0U, 0x68U, kLegSupBiosOwned);
    MockPciIo::set(0U, 0x1DU, 0U, kPciRegVendorDevice, 0x8D268086U);
    MockPciIo::set(0U, 0x1DU, 0U, kPciRegClassRev, 0x0C032005U);
    MockPciIo::set(0U, 0x1DU, 0U, kPciRegBar0, 0xFBF16000U);
    MockPciIo::set(0U, 0x1DU, 0U, kPciRegInterrupt, 0x00000115U);

    EhciDeviceInfo infos[4] {};
    ASSERT_EQ(probeAllEhciPci<MockPciIo>(infos, 4U), 2U);
    EXPECT_EQ(infos[0].device, 0x1AU);
    EXPECT_EQ(infos[1].device, 0x1DU);
    ASSERT_TRUE(enableEhciPci<MockPciIo>(infos[0]));
    EXPECT_EQ(
        victorios::hal::PciConfigSpace<MockPciIo>::readConfig32(0U, 0x1AU, 0U, kPciRegCommandStatus), 0x00000006U);

    MockPciIo::biosTicks = 2U;
    ASSERT_TRUE(performEhciBiosHandoff<MockPciIo>(infos[0], 0x68U, 8U));

    alignas(4096) uint8_t dma[kEhciDmaBytes] {};
    MockEhciMmio::reset();
    EhciDriver<MockEhciMmio, 8U> drv;
    ASSERT_EQ(drv.initialize(0x100000U, dma, 0x200000ULL), EhciStatus::Ok);
    EXPECT_EQ(drv.portCount(), 4U);

    // Pre-cleared active bit simulates immediate hardware completion.
    auto* qtd  = reinterpret_cast<EhciQtd*>(dma + 0x1080U);
    qtd->token = kQtdTokenHalted;
    EXPECT_EQ(drv.submitAsyncQtd(0U, 0x300000U), EhciStatus::Timeout);

    MockEhciMmio::regs[0x20U + kOpRegPortBase] = 0x0000102AU;
    ASSERT_EQ(drv.resetRootPort(0U), EhciStatus::Ok);
    EXPECT_EQ(MockEhciMmio::lastPortscWrite & kPortscChangeMask, 0U);
    EXPECT_NE(MockEhciMmio::lastPortscWrite & kPortscReset, 0U);

    MockEhciMmio::regs[0x20U + kOpRegUsbSts] = kStsUsbInt;
    EXPECT_NE(drv.acknowledgeInterrupt() & kStsUsbInt, 0U);
    EXPECT_EQ(MockEhciMmio::regs[0x20U + kOpRegUsbSts] & kStsUsbInt, 0U);
    drv.releaseToCompanion();
    EXPECT_EQ(MockEhciMmio::regs[0x20U + kOpRegConfigFlag], 0U);
}
