#include "usb/generic/xhci/XhciDriver.hpp"

#include <cstring>
#include <gtest/gtest.h>
#include <unordered_map>

namespace {

using namespace usb::generic::xhci;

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

struct MockXhciMmio {
    static inline std::unordered_map<uint32_t, uint32_t> regs {};
    static inline uint32_t doorbellCount { 0U };
    static inline uint32_t lastPortscWrite { 0U };

    static void reset()
    {
        regs.clear();
        doorbellCount              = 0U;
        lastPortscWrite            = 0U;
        regs[kCapRegCapLength]     = 0x20U;
        regs[kCapRegHcsParams1]    = (8U << 24U) | 16U;
        regs[kCapRegHccParams1]    = kHccAc64;
        regs[kCapRegDboff]         = 0x2000U;
        regs[kCapRegRtsoff]        = 0x1000U;
        regs[0x20U + kOpRegUsbSts] = kStsHalted;
    }

    static uint32_t read32(uintptr_t, uint32_t offset) noexcept
    {
        const auto it = regs.find(offset);
        return (it != regs.end()) ? it->second : 0U;
    }

    static void write32(uintptr_t, uint32_t offset, uint32_t value) noexcept
    {
        if (offset == 0x2000U) {
            ++doorbellCount;
            return;
        }
        if (offset == 0x20U + kOpRegUsbCmd && ((value & kCmdHcReset) != 0U)) {
            regs[offset] = value & ~kCmdHcReset;
            regs[0x20U + kOpRegUsbSts] &= ~kStsCnr;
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

TEST(XhciTest, ValidatesClassBar0PortscAndDma)
{
    EXPECT_TRUE(isXhciPciClass(0x0C033005U));
    EXPECT_FALSE(isXhciPciClass(0x0C032005U));
    EXPECT_EQ(decodeXhciBar0(0xFBF00004U, 0U), 0xFBF00000ULL);
    EXPECT_EQ(decodeXhciBar0(0xFBF00004U, 1U), 0x00000001FBF00000ULL);
    EXPECT_EQ(decodeXhciBar0(0xFBF01004U, 0U), 0ULL);
    EXPECT_EQ(decodeXhciBar0(0xFBF00001U, 0U), 0ULL);

    const uint32_t safe = sanitisePortscWrite(0x00FE0002U | 0x00000201U);
    EXPECT_EQ(safe & 0x00FE0002U, 0U);
    EXPECT_EQ(safe & 0x00000201U, 0x00000201U);

    EXPECT_TRUE(validateXhciDmaLayout(0x200000ULL, kXhciDmaBytes, 0U));
    EXPECT_FALSE(validateXhciDmaLayout(0x200010ULL, kXhciDmaBytes, kHccAc64));
    EXPECT_FALSE(validateXhciDmaLayout(0x100000000ULL, kXhciDmaBytes, 0U));
    EXPECT_TRUE(validateXhciDmaLayout(0x100000000ULL, kXhciDmaBytes, kHccAc64));
}

TEST(XhciTest, ProbesHost00140EnqueuesCommandsAndPollsEvents)
{
    MockPciIo::reset();
    MockPciIo::set(
        0U, 0x14U, 0U, kPciRegVendorDevice, (static_cast<uint32_t>(kC610XhciDeviceId) << 16U) | kIntelVendorId);
    MockPciIo::set(0U, 0x14U, 0U, kPciRegClassRev, 0x0C033005U);
    MockPciIo::set(0U, 0x14U, 0U, kPciRegBar0Low, 0xFBF00004U);
    MockPciIo::set(0U, 0x14U, 0U, kPciRegBar0High, 0U);
    MockPciIo::set(0U, 0x14U, 0U, kPciRegInterrupt, 0x0000042AU);
    MockPciIo::set(0U, 0x14U, 0U, kPciRegCommandStatus, 0xF9000000U);

    XhciDeviceInfo info {};
    ASSERT_TRUE(probeXhciPci<MockPciIo>(0U, 0x14U, 0U, info));
    EXPECT_EQ(info.bar0Phys, 0xFBF00000ULL);
    EXPECT_EQ(info.irqLine, 42U);
    ASSERT_TRUE(enableXhciPci<MockPciIo>(info));
    EXPECT_EQ(
        victorios::hal::PciConfigSpace<MockPciIo>::readConfig32(0U, 0x14U, 0U, kPciRegCommandStatus), 0x00000006U);

    alignas(64) uint8_t dma[kXhciDmaBytes] {};
    MockXhciMmio::reset();
    XhciDriver<MockXhciMmio, 8U> drv;
    ASSERT_EQ(drv.initialize(0x100000U, dma, 0x200000ULL), XhciStatus::Ok);
    EXPECT_EQ(drv.maxPorts(), 8U);

    XhciTrb cmd { 0x11U, 0U, 0U, (9U << 10U) };
    ASSERT_EQ(drv.enqueueCommand(cmd), XhciStatus::Ok);
    EXPECT_EQ(MockXhciMmio::doorbellCount, 1U);

    // Trigger event completion on slot 0.
    auto* evtRing      = reinterpret_cast<XhciTrb*>(dma + 0x0600U);
    evtRing[0].status  = 0x01000000U;
    evtRing[0].control = 1U;
    XhciTrb out {};
    ASSERT_EQ(drv.pollEvent(out), XhciStatus::Ok);
    EXPECT_EQ(out.status, 0x01000000U);
    EXPECT_EQ(drv.pollEvent(out), XhciStatus::WouldBlock);

    MockXhciMmio::regs[0x20U + kOpRegPortBase] = 0x00FE0203U;
    ASSERT_EQ(drv.resetRootPort(0U), XhciStatus::Ok);
    EXPECT_EQ(MockXhciMmio::lastPortscWrite & 0x00FE0002U, 0U);
    EXPECT_NE(MockXhciMmio::lastPortscWrite & kPortscReset, 0U);

    MockXhciMmio::regs[0x20U + kOpRegUsbSts] = kStsEint;
    EXPECT_NE(drv.acknowledgeInterrupt() & kStsEint, 0U);
    EXPECT_EQ(MockXhciMmio::regs[0x20U + kOpRegUsbSts] & kStsEint, 0U);
}
