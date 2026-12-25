#include "victorios/hal/LocalApic.hpp"

#include <gtest/gtest.h>
#include <utility>
#include <vector>

namespace {

using namespace victorios::hal;

struct MockPicPortIo {
    static inline std::vector<std::pair<uint16_t, uint8_t>> writes { };

    static void reset()
    {
        writes.clear();
    }

    static void writeByte(uint16_t port, uint8_t value) noexcept
    {
        writes.emplace_back(port, value);
    }

    static uint8_t readByte(uint16_t) noexcept
    {
        return 0U;
    }
};

static_assert(PortIoDevice<MockPicPortIo>);

struct MockMmio {
    static inline std::vector<std::pair<uint32_t, uint32_t>> writes { };
    static inline uint32_t fakeIdReg { 0x03000000U };
    static inline uint32_t fakeCurrentCount { 12345U };

    static void reset()
    {
        writes.clear();
    }

    static uint32_t read32(uintptr_t, uint32_t offset) noexcept
    {
        if (offset == kLapicRegId)
            return fakeIdReg;
        if (offset == kLapicRegTimerCurrentCount)
            return fakeCurrentCount;
        return 0U;
    }

    static void write32(uintptr_t, uint32_t offset, uint32_t value) noexcept
    {
        writes.emplace_back(offset, value);
    }
};

static_assert(MmioDevice<MockMmio>);

} // namespace

TEST(LocalApicTest, MasksLegacy8259PicAcrossBothChips)
{
    MockPicPortIo::reset();
    maskLegacyPic<MockPicPortIo>();

    const std::vector<std::pair<uint16_t, uint8_t>> expected {
        { kPic1CommandPort, 0x11U },
        { kPic2CommandPort, 0x11U },
        { kPic1DataPort, 0x20U },
        { kPic2DataPort, 0x28U },
        { kPic1DataPort, 0x04U },
        { kPic2DataPort, 0x02U },
        { kPic1DataPort, 0x01U },
        { kPic2DataPort, 0x01U },
        { kPic1DataPort, 0xFFU },
        { kPic2DataPort, 0xFFU },
    };
    EXPECT_EQ(MockPicPortIo::writes, expected);
}

TEST(LocalApicTest, ConfiguresSpuriousPeriodicTimerAndEoi)
{
    MockMmio::reset();
    const LocalApic<MockMmio> lapic(0xFFFFA00000000000ULL);

    lapic.initialize(0xFFU);
    lapic.startPeriodicTimer(32U, 500000U, kLapicTimerDivideBy16);
    lapic.sendEndOfInterrupt();

    const std::vector<std::pair<uint32_t, uint32_t>> expected {
        { kLapicRegSpurious, kLapicSpuriousEnableBit | 0xFFU },
        { kLapicRegTimerDivide, kLapicTimerDivideBy16 },
        { kLapicRegTimerLvt, kLapicTimerPeriodicBit | 32U },
        { kLapicRegTimerInitialCount, 500000U },
        { kLapicRegEoi, 0U },
    };
    EXPECT_EQ(MockMmio::writes, expected);
    EXPECT_EQ(lapic.readId(), 3U);
    EXPECT_EQ(lapic.readCurrentCount(), 12345U);
}
