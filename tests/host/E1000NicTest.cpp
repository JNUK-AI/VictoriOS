#include "victorios/hal/E1000Nic.hpp"

#include <gtest/gtest.h>
#include <unordered_map>
#include <vector>

namespace {

using namespace victorios::hal;

struct MockE1000Mmio {
    static inline std::unordered_map<uint32_t, uint32_t> regs {};
    static inline uint16_t eepromWords[3] { 0x5452U, 0x1200U, 0x5634U };
    static inline bool failEeprom { false };

    static void reset()
    {
        regs.clear();
        eepromWords[0] = 0x5452U;
        eepromWords[1] = 0x1200U;
        eepromWords[2] = 0x5634U;
        failEeprom     = false;
    }

    static uint32_t read32(uintptr_t, uint32_t offset) noexcept
    {
        const auto it = regs.find(offset);
        return it != regs.end() ? it->second : 0U;
    }

    static void write32(uintptr_t, uint32_t offset, uint32_t value) noexcept
    {
        if (offset == kE1000RegCtrl && (value & kE1000CtrlRst) != 0U) {
            regs[offset] = value & ~kE1000CtrlRst;
            return;
        }
        if (offset == kE1000RegEerd && (value & kE1000EerdStart) != 0U) {
            const uint8_t wordIdx = static_cast<uint8_t>((value >> 8U) & 0xFFU);
            const uint16_t w      = wordIdx < 3U ? eepromWords[wordIdx] : 0U;
            regs[offset]          = failEeprom ? 0U : ((static_cast<uint32_t>(w) << 16U) | kE1000EerdDone);
            return;
        }
        regs[offset] = value;
    }
};

static_assert(MmioDevice<MockE1000Mmio>);

} // namespace

TEST(E1000NicTest, InitializesFromRalRahAndTransmitsReceivesWithWraparound)
{
    MockE1000Mmio::reset();
    MockE1000Mmio::regs[kE1000RegRal0]   = 0x12005452U;
    MockE1000Mmio::regs[kE1000RegRah0]   = 0x00005634U; // AV bit initially clear
    MockE1000Mmio::regs[kE1000RegStatus] = kE1000StatusLu;

    alignas(4096) std::vector<uint8_t> dma(kE1000DmaPages * 4096U, 0xAAU);
    E1000Nic<MockE1000Mmio> nic;
    EXPECT_FALSE(nic.isInitialized());
    EXPECT_FALSE(nic.isLinkUp());

    const uint8_t emptyFrame[4] {};
    EXPECT_FALSE(nic.transmitFrame(emptyFrame));
    uint8_t rxOut[1518] {};
    size_t rxLen = 0U;
    EXPECT_FALSE(nic.receiveFrame(rxOut, rxLen));

    EXPECT_FALSE(nic.initialize(0U, dma.data(), 0x1000000ULL));
    EXPECT_FALSE(nic.initialize(0xFEE00000ULL, nullptr, 0x1000000ULL));
    EXPECT_FALSE(nic.initialize(0xFEE00000ULL, dma.data(), 0ULL));

    ASSERT_TRUE(nic.initialize(0xFEE00000ULL, dma.data(), 0x1000000ULL));
    EXPECT_TRUE(nic.isInitialized());
    EXPECT_TRUE(nic.isLinkUp());

    EXPECT_EQ(nic.macAddress()[0], 0x52U);
    EXPECT_EQ(nic.macAddress()[1], 0x54U);
    EXPECT_EQ(nic.macAddress()[2], 0x00U);
    EXPECT_EQ(nic.macAddress()[3], 0x12U);
    EXPECT_EQ(nic.macAddress()[4], 0x34U);
    EXPECT_EQ(nic.macAddress()[5], 0x56U);
    EXPECT_NE(MockE1000Mmio::regs[kE1000RegRah0] & (1U << 31U), 0U);
    EXPECT_EQ(MockE1000Mmio::regs[kE1000RegRdlen], 256U);
    EXPECT_EQ(MockE1000Mmio::regs[kE1000RegTdlen], 256U);
    EXPECT_EQ(MockE1000Mmio::regs[kE1000RegRdt], 15U);

    // Transmit 18 frames to wrap around the 16-slot TX ring.
    auto* txRing = reinterpret_cast<E1000TxDesc*>(dma.data() + 2048U);
    const uint8_t payload[60] { 0xFFU, 0xFFU, 0xFFU, 0xFFU, 0xFFU, 0xFFU, 0x52U, 0x54U };
    for (uint16_t i = 0U; i < 18U; ++i) {
        const uint16_t slot = static_cast<uint16_t>(i % kE1000TxDescCount);
        txRing[slot].status = kE1000TxStatDd;
        ASSERT_TRUE(nic.transmitFrame(payload));
        EXPECT_EQ(txRing[slot].length, 60U);
        EXPECT_EQ(txRing[slot].cmd, kE1000TxCmdEop | kE1000TxCmdIfcs | kE1000TxCmdRs);
        EXPECT_EQ(MockE1000Mmio::regs[kE1000RegTdt], static_cast<uint32_t>((i + 1U) % 16U));
    }

    // Reject oversized frame and stuck TX descriptor timeout.
    const std::vector<uint8_t> tooBig(kE1000MaxFrameBytes + 1U, 0x11U);
    EXPECT_FALSE(nic.transmitFrame(tooBig));
    EXPECT_FALSE(nic.transmitFrame(victorios::types::Span<const uint8_t>()));
    EXPECT_FALSE(nic.transmitFrame(payload)); // slot 2 DD was cleared by wraparound

    // Receive 17 frames to wrap around the 16-slot RX ring.
    auto* rxRing       = reinterpret_cast<E1000RxDesc*>(dma.data());
    uint8_t* rxBufBase = dma.data() + 4096U;
    EXPECT_FALSE(nic.receiveFrame(rxOut, rxLen));

    for (uint16_t i = 0U; i < 17U; ++i) {
        const uint16_t slot                        = static_cast<uint16_t>(i % kE1000RxDescCount);
        rxBufBase[slot * kE1000PacketBufSize + 0U] = static_cast<uint8_t>(i + 1U);
        rxBufBase[slot * kE1000PacketBufSize + 1U] = 0xABU;
        rxRing[slot].length                        = 64U;
        rxRing[slot].errors                        = 0U;
        rxRing[slot].status                        = kE1000RxStatDd | kE1000RxStatEop;

        ASSERT_TRUE(nic.receiveFrame(rxOut, rxLen));
        EXPECT_EQ(rxLen, 64U);
        EXPECT_EQ(rxOut[0], static_cast<uint8_t>(i + 1U));
        EXPECT_EQ(rxOut[1], 0xABU);
        EXPECT_EQ(rxRing[slot].status, 0U);
        EXPECT_EQ(MockE1000Mmio::regs[kE1000RegRdt], static_cast<uint32_t>(slot));
    }

    // Reject errored or non-EOP descriptors while advancing/recycling the ring slot.
    rxRing[1].length = 64U;
    rxRing[1].errors = 0x01U;
    rxRing[1].status = kE1000RxStatDd | kE1000RxStatEop;
    EXPECT_FALSE(nic.receiveFrame(rxOut, rxLen));
    EXPECT_EQ(rxLen, 0U);
    EXPECT_EQ(rxRing[1].status, 0U);
    EXPECT_EQ(rxRing[1].errors, 0U);

    rxRing[2].length = 64U;
    rxRing[2].errors = 0U;
    rxRing[2].status = kE1000RxStatDd; // missing EOP
    EXPECT_FALSE(nic.receiveFrame(rxOut, rxLen));
    EXPECT_EQ(rxLen, 0U);
    EXPECT_EQ(rxRing[2].status, 0U);

    // Trailing EOP fragment in slot 3 belongs to the dropped multi-descriptor frame and must be discarded.
    rxBufBase[3 * kE1000PacketBufSize] = 0xEEU;
    rxRing[3].length                   = 60U;
    rxRing[3].errors                   = 0U;
    rxRing[3].status                   = kE1000RxStatDd | kE1000RxStatEop;
    // Next complete standalone frame in slot 4 must be delivered cleanly.
    rxBufBase[4 * kE1000PacketBufSize] = 0x5CU;
    rxRing[4].length                   = 60U;
    rxRing[4].errors                   = 0U;
    rxRing[4].status                   = kE1000RxStatDd | kE1000RxStatEop;
    ASSERT_TRUE(nic.receiveFrame(rxOut, rxLen));
    EXPECT_EQ(rxLen, 60U);
    EXPECT_EQ(rxOut[0], 0x5CU);
}

TEST(E1000NicTest, FallsBackToEepromWhenRalRahAreZero)
{
    MockE1000Mmio::reset();
    alignas(4096) std::vector<uint8_t> dma(kE1000DmaPages * 4096U, 0U);
    E1000Nic<MockE1000Mmio> nic;

    MockE1000Mmio::failEeprom = true;
    EXPECT_FALSE(nic.initialize(0xFEE00000ULL, dma.data(), 0x2000000ULL));

    MockE1000Mmio::failEeprom = false;
    ASSERT_TRUE(nic.initialize(0xFEE00000ULL, dma.data(), 0x2000000ULL));
    EXPECT_EQ(nic.macAddress()[0], 0x52U);
    EXPECT_EQ(nic.macAddress()[5], 0x56U);
    EXPECT_EQ(MockE1000Mmio::regs[kE1000RegRal0], 0x12005452U);
    EXPECT_EQ(MockE1000Mmio::regs[kE1000RegRah0], 0x80005634U);

    // Interrupt control methods (enable, read/clear cause, disable).
    nic.enableInterrupts(kE1000ImsRxt0 | kE1000ImsTxdw);
    EXPECT_EQ(MockE1000Mmio::regs[kE1000RegIms], kE1000ImsRxt0 | kE1000ImsTxdw);
    MockE1000Mmio::regs[kE1000RegIcr] = kE1000ImsRxt0;
    EXPECT_EQ(nic.readAndClearInterrupts(), kE1000ImsRxt0);
    nic.disableInterrupts();
    EXPECT_EQ(MockE1000Mmio::regs[kE1000RegImc], 0xFFFFFFFFU);

    E1000Nic<MockE1000Mmio> uninitNic;
    uninitNic.enableInterrupts(kE1000ImsRxt0);
    uninitNic.disableInterrupts();
    EXPECT_EQ(uninitNic.readAndClearInterrupts(), 0U);
}
