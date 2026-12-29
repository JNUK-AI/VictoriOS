#include "victorios/hal/Pci.hpp"

#include <gtest/gtest.h>
#include <unordered_map>

namespace {

using namespace victorios::hal;

struct MockPciPortIo {
    static inline uint32_t lastAddress { 0U };
    static inline std::unordered_map<uint32_t, uint32_t> regs {};

    static void reset()
    {
        lastAddress = 0U;
        regs.clear();
    }

    static void writeDword(uint16_t port, uint32_t value) noexcept
    {
        if (port == kPciConfigAddressPort)
            lastAddress = value;
        else if (port == kPciConfigDataPort)
            regs[lastAddress] = value;
    }

    static uint32_t readDword(uint16_t port) noexcept
    {
        if (port == kPciConfigAddressPort)
            return lastAddress;
        if (port == kPciConfigDataPort) {
            const auto it = regs.find(lastAddress);
            return it != regs.end() ? it->second : 0xFFFFFFFFU;
        }
        return 0xFFFFFFFFU;
    }
};

static_assert(PortIo32Device<MockPciPortIo>);

void setPciReg(uint8_t dev, uint8_t fn, uint8_t off, uint32_t val)
{
    MockPciPortIo::regs[PciConfigSpace<MockPciPortIo>::encodeAddress(0U, dev, fn, off)] = val;
}

} // namespace

TEST(PciTest, EncodesAddressAndScansMultiFunctionAnd64BitBars)
{
    MockPciPortIo::reset();

    // Slot 3 function 0: unrelated multi-function bridge; function 2: Intel e1000 with 64-bit BAR0.
    setPciReg(3U, 0U, kPciRegVendorDevice, 0x12348086U);
    setPciReg(3U, 0U, kPciRegHeaderType, 0x00800000U);

    setPciReg(3U, 2U, kPciRegVendorDevice, (0x100EU << 16U) | 0x8086U);
    setPciReg(3U, 2U, kPciRegCommandStatus, 0x00000001U);
    setPciReg(3U, 2U, kPciRegBar0, 0xFEBC0004U); // 64-bit MMIO BAR
    setPciReg(3U, 2U, kPciRegBar1, 0x00000001U);
    setPciReg(3U, 2U, kPciRegInterrupt, 0x0000010BU);

    // Slot 5 function 0: IO-space BAR device.
    setPciReg(5U, 0U, kPciRegVendorDevice, (0x8139U << 16U) | 0x10ECU);
    setPciReg(5U, 0U, kPciRegBar0, 0x0000C001U);

    PciDeviceLocation loc {};
    ASSERT_TRUE(PciConfigSpace<MockPciPortIo>::findDevice(0x8086U, 0x100EU, loc));
    EXPECT_EQ(loc.bus, 0U);
    EXPECT_EQ(loc.device, 3U);
    EXPECT_EQ(loc.function, 2U);
    EXPECT_EQ(loc.vendorId, 0x8086U);
    EXPECT_EQ(loc.deviceId, 0x100EU);
    EXPECT_EQ(loc.irqLine, 11U);
    EXPECT_EQ(loc.irqPin, 1U);
    EXPECT_EQ(loc.bar0, 0x00000001FEBC0000ULL);
    EXPECT_EQ(PciConfigSpace<MockPciPortIo>::readVendorId(0U, 3U, 2U), 0x8086U);
    EXPECT_EQ(PciConfigSpace<MockPciPortIo>::readDeviceId(0U, 3U, 2U), 0x100EU);
    EXPECT_EQ(PciConfigSpace<MockPciPortIo>::readBar0(0U, 5U, 0U), 0ULL);

    PciConfigSpace<MockPciPortIo>::enableBusMasterAndMemory(0U, 3U, 2U);
    const uint32_t cmd = PciConfigSpace<MockPciPortIo>::readConfig32(0U, 3U, 2U, kPciRegCommandStatus);
    EXPECT_EQ(cmd, 0x00000007U);

    PciDeviceLocation missing {};
    EXPECT_FALSE(PciConfigSpace<MockPciPortIo>::findDevice(0x1AF4U, 0x1000U, missing));
}

TEST(PciTest, Decodes32BitBar0Properly)
{
    MockPciPortIo::reset();
    setPciReg(4U, 0U, kPciRegVendorDevice, (0x100EU << 16U) | 0x8086U);
    setPciReg(4U, 0U, kPciRegHeaderType, 0x00000000U);
    setPciReg(4U, 0U, kPciRegBar0, 0xFEB80000U);

    PciDeviceLocation loc {};
    ASSERT_TRUE(PciConfigSpace<MockPciPortIo>::findDevice(0x8086U, 0x100EU, loc));
    EXPECT_EQ(loc.device, 4U);
    EXPECT_EQ(loc.function, 0U);
    EXPECT_EQ(loc.bar0, 0x00000000FEB80000ULL);
    EXPECT_EQ(PciConfigSpace<MockPciPortIo>::readBar(0U, 4U, 0U, 6U), 0ULL);
}

TEST(PciTest, FindsAhciControllerByClassAndDecodesBar5)
{
    MockPciPortIo::reset();
    setPciReg(31U, 0U, kPciRegVendorDevice, (0x2918U << 16U) | 0x8086U);
    setPciReg(31U, 0U, kPciRegHeaderType, 0x00800000U);
    setPciReg(31U, 0U, kPciRegClassRev, 0x06010002U);

    setPciReg(31U, 2U, kPciRegVendorDevice, (0x2922U << 16U) | 0x8086U);
    setPciReg(31U, 2U, kPciRegClassRev, 0x01060102U);
    setPciReg(31U, 2U, kPciRegBar5, 0xFEBF0000U);
    setPciReg(31U, 2U, kPciRegInterrupt, 0x0000020EU);

    PciDeviceLocation ahciLoc {};
    ASSERT_TRUE(
        PciConfigSpace<MockPciPortIo>::findDeviceByClass(kPciClassStorage, kPciSubclassSata, kPciProgIfAhci, ahciLoc));
    EXPECT_EQ(ahciLoc.device, 31U);
    EXPECT_EQ(ahciLoc.function, 2U);
    EXPECT_EQ(ahciLoc.vendorId, 0x8086U);
    EXPECT_EQ(ahciLoc.deviceId, 0x2922U);
    EXPECT_EQ(ahciLoc.irqLine, 14U);
    EXPECT_EQ(ahciLoc.bar5, 0x00000000FEBF0000ULL);
    EXPECT_EQ(PciConfigSpace<MockPciPortIo>::readBar(0U, 31U, 2U, 5U), 0x00000000FEBF0000ULL);

    PciDeviceLocation missing {};
    EXPECT_FALSE(PciConfigSpace<MockPciPortIo>::findDeviceByClass(0x02U, 0x00U, 0x00U, missing));
}

TEST(PciTest, PreservesRw1cStatusBitsWhenEnablingBusMaster)
{
    MockPciPortIo::reset();
    // Status upper half contains R/W1C bits (e.g. 0xF900); lower half has IO space enabled (0x0001).
    setPciReg(2U, 0U, kPciRegCommandStatus, 0xF9000001U);
    PciConfigSpace<MockPciPortIo>::enableBusMasterAndMemory(0U, 2U, 0U);
    const uint32_t after = PciConfigSpace<MockPciPortIo>::readConfig32(0U, 2U, 0U, kPciRegCommandStatus);
    EXPECT_EQ(after, 0x00000007U);
}

TEST(PciTest, TraversesMultiBusBridgesSafelyAndFindsDualI210)
{
    MockPciPortIo::reset();
    auto setBusReg = [](uint8_t bus, uint8_t dev, uint8_t fn, uint8_t off, uint32_t val) {
        MockPciPortIo::regs[PciConfigSpace<MockPciPortIo>::encodeAddress(bus, dev, fn, off)] = val;
    };

    // Root port 00:1c.2 -> bus 5 (Intel I210 #1)
    setBusReg(0U, 0x1CU, 0U, kPciRegVendorDevice, (0x8D10U << 16U) | 0x8086U);
    setBusReg(0U, 0x1CU, 0U, kPciRegHeaderType, 0x00810000U); // multi-function Type-1 bridge
    setBusReg(0U, 0x1CU, 0U, kPciRegBusNumbers, 0x00040400U);
    setBusReg(0U, 0x1CU, 2U, kPciRegVendorDevice, (0x8D14U << 16U) | 0x8086U);
    setBusReg(0U, 0x1CU, 2U, kPciRegHeaderType, 0x00010000U);
    setBusReg(0U, 0x1CU, 2U, kPciRegBusNumbers, 0x00050500U);
    // Root port 00:1c.3 -> bus 6 (Intel I210 #2)
    setBusReg(0U, 0x1CU, 3U, kPciRegVendorDevice, (0x8D16U << 16U) | 0x8086U);
    setBusReg(0U, 0x1CU, 3U, kPciRegHeaderType, 0x00010000U);
    setBusReg(0U, 0x1CU, 3U, kPciRegBusNumbers, 0x00060600U);

    // Malformed cyclic bridge on bus 4 looping back to bus 0.
    setBusReg(4U, 0U, 0U, kPciRegVendorDevice, (0x1234U << 16U) | 0x8086U);
    setBusReg(4U, 0U, 0U, kPciRegHeaderType, 0x00010000U);
    setBusReg(4U, 0U, 0U, kPciRegBusNumbers, 0x00000004U);

    // Dual Intel I210 GbE controllers behind root ports.
    setBusReg(5U, 0U, 0U, kPciRegVendorDevice, (0x1533U << 16U) | 0x8086U);
    setBusReg(5U, 0U, 0U, kPciRegBar0, 0xFBD00000U);
    setBusReg(5U, 0U, 0U, kPciRegInterrupt, 0x00000112U);
    setBusReg(6U, 0U, 0U, kPciRegVendorDevice, (0x1533U << 16U) | 0x8086U);
    setBusReg(6U, 0U, 0U, kPciRegBar0, 0xFBC00000U);
    setBusReg(6U, 0U, 0U, kPciRegInterrupt, 0x00000113U);

    PciDeviceLocation nics[4] {};
    const size_t count = PciConfigSpace<MockPciPortIo>::findDevicesAllBuses(0x8086U, 0x1533U, nics, 4U);
    ASSERT_EQ(count, 2U);
    EXPECT_EQ(nics[0].bus, 5U);
    EXPECT_EQ(nics[0].bar0, 0xFBD00000ULL);
    EXPECT_EQ(nics[1].bus, 6U);
    EXPECT_EQ(nics[1].bar0, 0xFBC00000ULL);

    PciDeviceLocation single {};
    ASSERT_TRUE(PciConfigSpace<MockPciPortIo>::findDeviceAllBuses(0x8086U, 0x1533U, single));
    EXPECT_EQ(single.bus, 5U);
    EXPECT_FALSE(PciConfigSpace<MockPciPortIo>::findDeviceByClassAllBuses(0x03U, 0x00U, 0x00U, single));
}
