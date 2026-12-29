#include "net/intel/i210/I210Driver.hpp"

#include <cstring>
#include <gtest/gtest.h>
#include <unordered_map>

namespace {

using namespace net::intel::i210;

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

struct MockI210Mmio {
    static inline std::unordered_map<uint32_t, uint32_t> regs {};
    static inline uint32_t resetPollsRemaining { 0U };

    static void reset()
    {
        regs.clear();
        resetPollsRemaining = 0U;
        regs[kRegRal0]      = 0x78563412U;
        regs[kRegRah0]      = 0x0000BC9AU;
        regs[kRegStatus]    = kStatusLu;
    }

    static uint32_t read32(uintptr_t, uint32_t offset) noexcept
    {
        if (offset == kRegCtrl && resetPollsRemaining > 0U) {
            --resetPollsRemaining;
            if (resetPollsRemaining == 0U)
                regs[kRegCtrl] &= ~kCtrlRst;
        }
        const auto it = regs.find(offset);
        return (it != regs.end()) ? it->second : 0U;
    }

    static void write32(uintptr_t, uint32_t offset, uint32_t value) noexcept
    {
        if (offset == kRegEicr) {
            regs[kRegEicr] &= ~value;
            return;
        }
        if (offset == kRegCtrl && ((value & kCtrlRst) != 0U)) {
            regs[kRegCtrl]      = value;
            resetPollsRemaining = 2U;
            return;
        }
        if (offset == kRegMdic) {
            regs[kRegMdic] = value | kMdicReady;
            return;
        }
        regs[offset] = value;
    }
};

} // namespace

TEST(I210Test, ValidatesIdsBarsMacsDmaAndFrames)
{
    EXPECT_TRUE(isSupportedI210Id(kIntelVendorId, kI210DeviceId));
    EXPECT_TRUE(isSupportedI210Id(kIntelVendorId, kI211DeviceId));
    EXPECT_TRUE(isSupportedI210Id(kIntelVendorId, kIgb82576DeviceId));
    EXPECT_FALSE(isSupportedI210Id(0x10ECU, kI210DeviceId));

    EXPECT_EQ(decodeMmioBar(0xFBD00000U, kMinBar0Bytes), 0xFBD00000U);
    EXPECT_EQ(decodeMmioBar(0xFBD00001U, kMinBar0Bytes), 0U);
    EXPECT_EQ(decodeMmioBar(0xFBD01000U, kMinBar0Bytes), 0U);

    const uint8_t validMac[6] { 0x12U, 0x34U, 0x56U, 0x78U, 0x9AU, 0xBCU };
    const uint8_t zeroMac[6] {};
    const uint8_t mcastMac[6] { 0x01U, 0x00U, 0x5EU, 0x00U, 0x00U, 0x01U };
    EXPECT_TRUE(isValidMacAddress(validMac));
    EXPECT_FALSE(isValidMacAddress(zeroMac));
    EXPECT_FALSE(isValidMacAddress(mcastMac));

    EXPECT_TRUE(isValidDmaRingLayout(0x200000ULL, kTotalDmaBytes));
    EXPECT_FALSE(isValidDmaRingLayout(0x200040ULL, kTotalDmaBytes));
    EXPECT_FALSE(isValidDmaRingLayout(0x200000ULL, kTotalDmaBytes - 1U));

    EXPECT_TRUE(isValidFrameLength(64U));
    EXPECT_FALSE(isValidFrameLength(13U));
    EXPECT_FALSE(isValidFrameLength(1519U));
}

TEST(I210Test, DiscoversDualHostControllersBehindRootPorts)
{
    MockPciIo::reset();
    MockPciIo::set(0U, 0x1CU, 0U, kPciRegVendorDevice, 0x8D108086U);
    MockPciIo::set(0U, 0x1CU, 0U, victorios::hal::kPciRegHeaderType, 0x00810000U);
    MockPciIo::set(0U, 0x1CU, 0U, victorios::hal::kPciRegBusNumbers, 0x00040400U);
    MockPciIo::set(0U, 0x1CU, 2U, kPciRegVendorDevice, 0x8D148086U);
    MockPciIo::set(0U, 0x1CU, 2U, victorios::hal::kPciRegHeaderType, 0x00010000U);
    MockPciIo::set(0U, 0x1CU, 2U, victorios::hal::kPciRegBusNumbers, 0x00050500U);
    MockPciIo::set(0U, 0x1CU, 3U, kPciRegVendorDevice, 0x8D168086U);
    MockPciIo::set(0U, 0x1CU, 3U, victorios::hal::kPciRegHeaderType, 0x00010000U);
    MockPciIo::set(0U, 0x1CU, 3U, victorios::hal::kPciRegBusNumbers, 0x00060600U);

    MockPciIo::set(5U, 0U, 0U, kPciRegVendorDevice, (static_cast<uint32_t>(kI210DeviceId) << 16U) | kIntelVendorId);
    MockPciIo::set(5U, 0U, 0U, kPciRegBar0, 0xFBD00000U);
    MockPciIo::set(5U, 0U, 0U, kPciRegBar3, 0xFBD80000U);
    MockPciIo::set(5U, 0U, 0U, kPciRegInterrupt, 0x00000112U);
    MockPciIo::set(5U, 0U, 0U, kPciRegCommandStatus, 0xF9000001U);

    MockPciIo::set(6U, 0U, 0U, kPciRegVendorDevice, (static_cast<uint32_t>(kI210DeviceId) << 16U) | kIntelVendorId);
    MockPciIo::set(6U, 0U, 0U, kPciRegBar0, 0xFBC00000U);
    MockPciIo::set(6U, 0U, 0U, kPciRegBar3, 0xFBC80000U);
    MockPciIo::set(6U, 0U, 0U, kPciRegInterrupt, 0x00000113U);

    I210DeviceInfo infos[4] {};
    ASSERT_EQ(probeAllI210Pci<MockPciIo>(infos, 4U), 2U);
    EXPECT_EQ(infos[0].bus, 5U);
    EXPECT_EQ(infos[0].bar0Phys, 0xFBD00000ULL);
    EXPECT_EQ(infos[0].bar3Phys, 0xFBD80000ULL);
    EXPECT_EQ(infos[1].bus, 6U);
    EXPECT_EQ(infos[1].bar0Phys, 0xFBC00000ULL);
    EXPECT_EQ(infos[1].irqLine, 19U);

    ASSERT_TRUE(enableI210Pci<MockPciIo>(infos[0]));
    EXPECT_EQ(victorios::hal::PciConfigSpace<MockPciIo>::readConfig32(5U, 0U, 0U, kPciRegCommandStatus), 0x00000007U);
}

TEST(I210Test, InitializesTransfersFramesAndZeroesErrors)
{
    alignas(128) uint8_t dma[kTotalDmaBytes] {};
    MockI210Mmio::reset();

    I210Driver<MockI210Mmio, 8U> drv;
    ASSERT_EQ(drv.initialize(0x100000U, dma, 0x200000ULL), I210Status::Ok);
    EXPECT_NE(MockI210Mmio::regs[kRegCtrl] & kCtrlSlu, 0U);
    EXPECT_EQ(MockI210Mmio::regs[kRegCtrl] & kCtrlLrst, 0U);
    EXPECT_EQ(MockI210Mmio::regs[kRegCtrlExt] & kCtrlExtDriverInit, kCtrlExtDriverInit);
    EXPECT_EQ(MockI210Mmio::regs[kRegMdic], kMdicPhyAutonegRestart | kMdicReady);
    EXPECT_EQ(MockI210Mmio::regs[kRegSrrctl0], kSrrctlAdvOneBuf2K);
    EXPECT_TRUE(drv.isInitialized());
    EXPECT_TRUE(drv.isLinkUp());
    EXPECT_EQ(drv.macByte(0U), 0x12U);
    EXPECT_EQ(drv.macByte(5U), 0xBCU);

    uint8_t frame[64] {};
    frame[0]  = 0xAAU;
    frame[63] = 0x55U;
    ASSERT_EQ(drv.transmitFrame(victorios::types::Span<const uint8_t>(frame, sizeof(frame))), I210Status::Ok);
    EXPECT_EQ(MockI210Mmio::regs[kRegTdt0], 1U);

    // Simulate an advanced one-buffer received frame write-back in RX slot 0.
    auto* rxRing          = reinterpret_cast<I210RxDesc*>(dma);
    rxRing[0].pktAddr     = 0xDEADBEEFULL;
    rxRing[0].statusError = static_cast<uint32_t>(kDescStatDd | kDescStatEop);
    rxRing[0].length      = 64U;
    std::memcpy(dma + kRxBufOffset, frame, sizeof(frame));
    uint8_t rxOut[128] {};
    size_t rxLen = 0U;
    ASSERT_EQ(drv.receiveFrame(victorios::types::Span<uint8_t>(rxOut, sizeof(rxOut)), rxLen), I210Status::Ok);
    EXPECT_EQ(rxLen, 64U);
    EXPECT_EQ(std::memcmp(frame, rxOut, 64U), 0);
    EXPECT_EQ(rxRing[0].pktAddr, 0x200000ULL + kRxBufOffset);
    EXPECT_EQ(rxRing[0].statusError, 0U);

    // Simulate descriptor error in RX slot 1 and verify buffer zeroing and address restoration.
    rxRing[1].pktAddr     = 0xCAFEBABEULL;
    rxRing[1].statusError = (1U << 31U) | static_cast<uint32_t>(kDescStatDd | kDescStatEop);
    rxRing[1].length      = 64U;
    std::memset(dma + kRxBufOffset + kPacketBufBytes, 0xEE, 64U);
    EXPECT_EQ(
        drv.receiveFrame(victorios::types::Span<uint8_t>(rxOut, sizeof(rxOut)), rxLen), I210Status::HardwareError);
    EXPECT_EQ(dma[kRxBufOffset + kPacketBufBytes], 0U);
    EXPECT_EQ(rxRing[1].pktAddr, 0x200000ULL + kRxBufOffset + kPacketBufBytes);

    drv.setInterruptsEnabled(true);
    MockI210Mmio::regs[kRegEicr] = 0x01U;
    EXPECT_EQ(drv.acknowledgeInterrupt(), 0x01U);
    EXPECT_EQ(MockI210Mmio::regs[kRegEicr], 0U);
}

TEST(I210Test, PreservesTxSentinelSlotAndDisablesQueuesOnEnableTimeout)
{
    alignas(128) uint8_t dma[kTotalDmaBytes] {};
    MockI210Mmio::reset();
    I210Driver<MockI210Mmio, 4U> drv;
    ASSERT_EQ(drv.initialize(0x100000U, dma, 0x200000ULL), I210Status::Ok);

    uint8_t frame[64] {};
    const auto span = victorios::types::Span<const uint8_t>(frame, sizeof(frame));
    // Fill kRingDescCount - 1 (15) descriptors; the 16th must return WouldBlock so TDT != TDH.
    for (uint16_t i = 0U; i < kRingDescCount - 1U; ++i)
        ASSERT_EQ(drv.transmitFrame(span), I210Status::Ok);
    EXPECT_EQ(MockI210Mmio::regs[kRegTdt0], static_cast<uint32_t>(kRingDescCount - 1U));
    EXPECT_EQ(drv.transmitFrame(span), I210Status::WouldBlock);
    EXPECT_EQ(MockI210Mmio::regs[kRegTdt0], static_cast<uint32_t>(kRingDescCount - 1U));

    // Stuck RXDCTL0/TXDCTL0 readback must trigger disableQueuesOnFailure().
    struct StuckQueueMmio : MockI210Mmio {
        static uint32_t read32(uintptr_t base, uint32_t offset) noexcept
        {
            if ((offset == kRegRxdctl0) || (offset == kRegTxdctl0))
                return 0U;
            return MockI210Mmio::read32(base, offset);
        }
    };
    MockI210Mmio::reset();
    I210Driver<StuckQueueMmio, 4U> badDrv;
    EXPECT_EQ(badDrv.initialize(0x100000U, dma, 0x200000ULL), I210Status::Timeout);
    EXPECT_EQ(MockI210Mmio::regs[kRegRctl], 0U);
    EXPECT_EQ(MockI210Mmio::regs[kRegTctl], 0U);
    EXPECT_EQ(MockI210Mmio::regs[kRegRxdctl0], 0U);
    EXPECT_EQ(MockI210Mmio::regs[kRegTxdctl0], 0U);
}
