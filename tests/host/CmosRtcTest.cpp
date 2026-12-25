#include "victorios/hal/CmosRtc.hpp"

#include <gtest/gtest.h>
#include <vector>

namespace {

struct MockRtcState {
    uint8_t regs[128] { };
    uint8_t indexReg { 0U };
    uint32_t uipBusyRemaining { 0U };
    bool forceUipStuck { false };
    uint32_t secondReadTrigger { 0U };
    uint32_t secondReadsSeen { 0U };
    bool flipSecondOnce { false };
    bool failAllSnapshots { false };
    std::vector<uint8_t> writtenRegs;
    std::vector<uint8_t> writtenVals;
};

struct MockRtcPortIo {
    static inline MockRtcState state { };

    static void reset() noexcept
    {
        state = MockRtcState { };
    }

    static void writeByte(uint16_t port, uint8_t value) noexcept
    {
        if (port == victorios::hal::kCmosIndexPort) {
            state.indexReg = static_cast<uint8_t>(value & victorios::hal::kCmosIndexMask);
        } else if (port == victorios::hal::kCmosDataPort) {
            state.regs[state.indexReg] = value;
            state.writtenRegs.push_back(state.indexReg);
            state.writtenVals.push_back(value);
        }
    }

    static uint8_t readByte(uint16_t port) noexcept
    {
        if (port != victorios::hal::kCmosDataPort)
            return 0U;

        const uint8_t idx = state.indexReg;
        if (idx == victorios::hal::kRtcRegStatusA) {
            if (state.forceUipStuck)
                return static_cast<uint8_t>(state.regs[idx] | victorios::hal::kRtcStatusAUip);
            if (state.uipBusyRemaining > 0U) {
                --state.uipBusyRemaining;
                return static_cast<uint8_t>(state.regs[idx] | victorios::hal::kRtcStatusAUip);
            }
            return static_cast<uint8_t>(state.regs[idx] & ~victorios::hal::kRtcStatusAUip);
        }

        if (idx == victorios::hal::kRtcRegSeconds) {
            ++state.secondReadsSeen;
            if (state.failAllSnapshots)
                return static_cast<uint8_t>((state.secondReadsSeen) & 0x0FU);
            if (state.flipSecondOnce && state.secondReadsSeen == 1U)
                return 0x58U;
        }
        return state.regs[idx];
    }
};

static_assert(victorios::hal::PortIoDevice<MockRtcPortIo>);

} // namespace

TEST(CmosRtcTest, ConvertsBcdCalendarAndEpochHelpers)
{
    using namespace victorios::hal;

    EXPECT_EQ(bcdToBinary(0x00U), 0U);
    EXPECT_EQ(bcdToBinary(0x59U), 59U);
    EXPECT_EQ(bcdToBinary(0x99U), 99U);
    EXPECT_EQ(bcdToBinary(0x1AU), 0xFFU);
    EXPECT_EQ(bcdToBinary(0xA0U), 0xFFU);

    EXPECT_EQ(binaryToBcd(0U), 0x00U);
    EXPECT_EQ(binaryToBcd(42U), 0x42U);
    EXPECT_EQ(binaryToBcd(99U), 0x99U);
    EXPECT_EQ(binaryToBcd(100U), 0xFFU);

    EXPECT_TRUE(isLeapYear(2000U));
    EXPECT_TRUE(isLeapYear(2024U));
    EXPECT_FALSE(isLeapYear(1900U));
    EXPECT_FALSE(isLeapYear(2100U));
    EXPECT_EQ(daysInMonth(2024U, 2U), 29U);
    EXPECT_EQ(daysInMonth(2026U, 2U), 28U);
    EXPECT_EQ(daysInMonth(2026U, 4U), 30U);
    EXPECT_EQ(daysInMonth(2026U, 12U), 31U);
    EXPECT_EQ(daysInMonth(2026U, 13U), 0U);

    EXPECT_FALSE(isValidDateTime(RtcDateTime { 1969U, 12U, 31U, 23U, 59U, 59U }));
    EXPECT_FALSE(isValidDateTime(RtcDateTime { 2026U, 2U, 29U, 0U, 0U, 0U }));
    EXPECT_FALSE(isValidDateTime(RtcDateTime { 2026U, 12U, 14U, 24U, 0U, 0U }));
    EXPECT_FALSE(isValidDateTime(RtcDateTime { 2026U, 12U, 14U, 12U, 60U, 0U }));
    EXPECT_FALSE(isValidDateTime(RtcDateTime { 2026U, 12U, 14U, 12U, 0U, 60U }));

    int64_t epoch = 0LL;
    EXPECT_FALSE(dateTimeToEpochSeconds(RtcDateTime { 2026U, 13U, 1U, 0U, 0U, 0U }, epoch));
    ASSERT_TRUE(dateTimeToEpochSeconds(RtcDateTime { 1970U, 1U, 1U, 0U, 0U, 0U }, epoch));
    EXPECT_EQ(epoch, 0LL);

    ASSERT_TRUE(dateTimeToEpochSeconds(RtcDateTime { 2026U, 12U, 14U, 12U, 55U, 57U }, epoch));
    EXPECT_EQ(epoch, 1797252957LL);

    RtcDateTime roundTrip { };
    EXPECT_FALSE(epochSecondsToDateTime(-1LL, roundTrip));
    EXPECT_FALSE(epochSecondsToDateTime(253402300800LL, roundTrip));
    ASSERT_TRUE(epochSecondsToDateTime(epoch, roundTrip));
    EXPECT_EQ(roundTrip.year, 2026U);
    EXPECT_EQ(roundTrip.month, 12U);
    EXPECT_EQ(roundTrip.day, 14U);
    EXPECT_EQ(roundTrip.hour, 12U);
    EXPECT_EQ(roundTrip.minute, 55U);
    EXPECT_EQ(roundTrip.second, 57U);
    EXPECT_EQ(roundTrip.weekday, 1U); // Monday
    EXPECT_EQ(roundTrip.yearday, 347U);

    // Leap day round-trip on century boundary 2000-02-29 (Tuesday).
    ASSERT_TRUE(dateTimeToEpochSeconds(RtcDateTime { 2000U, 2U, 29U, 23U, 59U, 59U }, epoch));
    ASSERT_TRUE(epochSecondsToDateTime(epoch, roundTrip));
    EXPECT_EQ(roundTrip.year, 2000U);
    EXPECT_EQ(roundTrip.month, 2U);
    EXPECT_EQ(roundTrip.day, 29U);
    EXPECT_EQ(roundTrip.weekday, 2U);

    char iso[32] { };
    EXPECT_EQ(formatIso8601(roundTrip, nullptr, sizeof(iso)), 0U);
    EXPECT_EQ(formatIso8601(roundTrip, iso, kRtcIso8601Length - 1U), 0U);
    EXPECT_EQ(formatIso8601(RtcDateTime { 1969U, 1U, 1U, 0U, 0U, 0U }, iso, sizeof(iso)), 0U);
    ASSERT_EQ(formatIso8601(roundTrip, iso, sizeof(iso)), kRtcIso8601Length);
    EXPECT_STREQ(iso, "2000-02-29T23:59:59Z\n");
}

TEST(CmosRtcTest, ReadsBcdAndBinaryAndTwelveHourModesWithRolloverRetry)
{
    using namespace victorios::hal;
    using Rtc = CmosRtc<MockRtcPortIo>;

    MockRtcPortIo::reset();
    MockRtcPortIo::state.regs[kRtcRegStatusD] = kRtcStatusDVrt;
    EXPECT_TRUE(Rtc::isPowerValid());
    MockRtcPortIo::state.regs[kRtcRegStatusD] = 0U;
    EXPECT_FALSE(Rtc::isPowerValid());

    // BCD 24h mode with century register and UIP busy + one rollover retry.
    MockRtcPortIo::state.regs[kRtcRegStatusB] = kRtcStatusB24Hour;
    MockRtcPortIo::state.regs[kRtcRegCentury] = 0x20U;
    MockRtcPortIo::state.regs[kRtcRegYear]    = 0x26U;
    MockRtcPortIo::state.regs[kRtcRegMonth]   = 0x12U;
    MockRtcPortIo::state.regs[kRtcRegDay]     = 0x14U;
    MockRtcPortIo::state.regs[kRtcRegHours]   = 0x15U;
    MockRtcPortIo::state.regs[kRtcRegMinutes] = 0x04U;
    MockRtcPortIo::state.regs[kRtcRegSeconds] = 0x59U;
    MockRtcPortIo::state.uipBusyRemaining     = 2U;
    MockRtcPortIo::state.flipSecondOnce       = true;

    RtcDateTime dt { };
    ASSERT_TRUE(Rtc::readDateTime(dt, 100U));
    EXPECT_EQ(dt.year, 2026U);
    EXPECT_EQ(dt.month, 12U);
    EXPECT_EQ(dt.day, 14U);
    EXPECT_EQ(dt.hour, 15U);
    EXPECT_EQ(dt.minute, 4U);
    EXPECT_EQ(dt.second, 59U);

    // Binary + 12h mode: 12 AM -> 0, 12 PM -> 12, 11 PM -> 23, zero century fallback (<70 -> 2000, >=70 -> 1900).
    MockRtcPortIo::reset();
    MockRtcPortIo::state.regs[kRtcRegStatusB] = kRtcStatusBBinary;
    MockRtcPortIo::state.regs[kRtcRegCentury] = 0U;
    MockRtcPortIo::state.regs[kRtcRegYear]    = 99U;
    MockRtcPortIo::state.regs[kRtcRegMonth]   = 12U;
    MockRtcPortIo::state.regs[kRtcRegDay]     = 31U;
    MockRtcPortIo::state.regs[kRtcRegHours]   = 12U; // 12 AM -> 00h
    MockRtcPortIo::state.regs[kRtcRegMinutes] = 1U;
    MockRtcPortIo::state.regs[kRtcRegSeconds] = 2U;

    int64_t epoch = 0LL;
    ASSERT_TRUE(Rtc::readEpochSeconds(epoch));
    ASSERT_TRUE(epochSecondsToDateTime(epoch, dt));
    EXPECT_EQ(dt.year, 1999U);
    EXPECT_EQ(dt.hour, 0U);

    MockRtcPortIo::state.regs[kRtcRegYear]  = 26U;
    MockRtcPortIo::state.regs[kRtcRegHours] = static_cast<uint8_t>(11U | kRtcHourPmBit);
    ASSERT_TRUE(Rtc::readDateTime(dt));
    EXPECT_EQ(dt.year, 2026U);
    EXPECT_EQ(dt.hour, 23U);

    // UIP timeout, non-converging snapshots, invalid 12h hour, and bad BCD digits.
    MockRtcPortIo::state.forceUipStuck = true;
    EXPECT_FALSE(Rtc::readEpochSeconds(epoch, 4U));
    MockRtcPortIo::state.forceUipStuck = false;

    MockRtcPortIo::state.failAllSnapshots = true;
    EXPECT_FALSE(Rtc::readDateTime(dt, 10U));
    MockRtcPortIo::state.failAllSnapshots = false;

    MockRtcPortIo::state.regs[kRtcRegHours] = 13U;
    EXPECT_FALSE(Rtc::readDateTime(dt));

    MockRtcPortIo::state.regs[kRtcRegStatusB] = kRtcStatusB24Hour;
    MockRtcPortIo::state.regs[kRtcRegSeconds] = 0xAAU;
    EXPECT_FALSE(Rtc::readDateTime(dt));
}

TEST(CmosRtcTest, WritesDateTimeAndEpochInBcdAndBinaryTwelveHourModes)
{
    using namespace victorios::hal;
    using Rtc = CmosRtc<MockRtcPortIo>;

    MockRtcPortIo::reset();
    MockRtcPortIo::state.regs[kRtcRegStatusB] = kRtcStatusB24Hour;

    EXPECT_FALSE(Rtc::writeEpochSeconds(-5LL));
    EXPECT_FALSE(Rtc::writeDateTime(RtcDateTime { 1969U, 1U, 1U, 0U, 0U, 0U }));

    ASSERT_TRUE(Rtc::writeEpochSeconds(1797252957LL)); // 2026-12-14T12:55:57Z (Monday)
    ASSERT_FALSE(MockRtcPortIo::state.writtenVals.empty());
    EXPECT_EQ(MockRtcPortIo::state.writtenVals.front(), static_cast<uint8_t>(kRtcStatusB24Hour | kRtcStatusBSet));
    EXPECT_EQ(MockRtcPortIo::state.writtenVals.back(), kRtcStatusB24Hour);

    RtcDateTime verify { };
    ASSERT_TRUE(Rtc::readDateTime(verify));
    EXPECT_EQ(verify.year, 2026U);
    EXPECT_EQ(verify.month, 12U);
    EXPECT_EQ(verify.day, 14U);
    EXPECT_EQ(verify.hour, 12U);
    EXPECT_EQ(verify.minute, 55U);
    EXPECT_EQ(verify.second, 57U);

    // Binary 12-hour mode preserves format and handles midnight (00h -> 12 AM).
    MockRtcPortIo::reset();
    MockRtcPortIo::state.regs[kRtcRegStatusB] = kRtcStatusBBinary;
    ASSERT_TRUE(Rtc::writeDateTime(RtcDateTime { 2026U, 1U, 2U, 0U, 30U, 45U }));
    EXPECT_EQ(MockRtcPortIo::state.regs[kRtcRegHours], 12U);
    ASSERT_TRUE(Rtc::readDateTime(verify));
    EXPECT_EQ(verify.hour, 0U);
    EXPECT_EQ(verify.minute, 30U);
    EXPECT_EQ(verify.second, 45U);
}
