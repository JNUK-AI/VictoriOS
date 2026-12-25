#include "victorios/libc/TimeAndPath.hpp"

#include <gtest/gtest.h>

TEST(LibcPosixTest, ConvertsEpochToCalendarAndBackAcrossLeapAndNegativeYears)
{
    EXPECT_TRUE(victorios::libc::isLeapYear(2000LL));
    EXPECT_FALSE(victorios::libc::isLeapYear(1900LL));
    EXPECT_TRUE(victorios::libc::isLeapYear(2024LL));
    EXPECT_EQ(victorios::libc::daysInMonth(2024LL, 1), 29);
    EXPECT_EQ(victorios::libc::daysInMonth(2025LL, 1), 28);
    EXPECT_EQ(victorios::libc::daysInMonth(2025LL, 99), 30);

    victorios::libc::CalendarTime tm { };
    victorios::libc::epochToCalendar(0LL, tm);
    EXPECT_EQ(tm.year, 70);
    EXPECT_EQ(tm.mon, 0);
    EXPECT_EQ(tm.mday, 1);
    EXPECT_EQ(tm.wday, 4);
    EXPECT_EQ(victorios::libc::calendarToEpoch(tm), 0LL);

    // 2026-12-14 00:00:00Z = 1797206400
    victorios::libc::epochToCalendar(1797206400LL, tm);
    EXPECT_EQ(tm.year, 126);
    EXPECT_EQ(tm.mon, 11);
    EXPECT_EQ(tm.mday, 14);
    EXPECT_EQ(victorios::libc::calendarToEpoch(tm), 1797206400LL);

    // Negative epoch (1969-12-31 23:59:59Z = -1)
    victorios::libc::epochToCalendar(-1LL, tm);
    EXPECT_EQ(tm.year, 69);
    EXPECT_EQ(tm.mon, 11);
    EXPECT_EQ(tm.mday, 31);
    EXPECT_EQ(tm.hour, 23);
    EXPECT_EQ(tm.min, 59);
    EXPECT_EQ(tm.sec, 59);
    EXPECT_EQ(victorios::libc::calendarToEpoch(tm), -1LL);

    // Overflowing month & seconds normalization
    victorios::libc::CalendarTime norm { 65, 0, 0, 1, 13, 120, 0, 0, 0 };
    const int64_t normEpoch = victorios::libc::calendarToEpoch(norm);
    EXPECT_GT(normEpoch, 0LL);
    EXPECT_EQ(norm.year, 121);
    EXPECT_EQ(norm.mon, 1);
    EXPECT_EQ(norm.sec, 5);

    victorios::libc::CalendarTime negMon { 0, 0, 0, 1, -1, 70, 0, 0, 0 };
    EXPECT_LT(victorios::libc::calendarToEpoch(negMon), 0LL);
    EXPECT_EQ(negMon.year, 69);
    EXPECT_EQ(negMon.mon, 11);

    // Extreme years use the closed-form conversion (no per-year loop).
    victorios::libc::CalendarTime huge { 0, 0, 0, 1, 0, 2147483647, 3, 0, 0 };
    EXPECT_EQ(victorios::libc::calendarToEpoch(huge), 67768036160140800LL);
    victorios::libc::CalendarTime back { };
    victorios::libc::epochToCalendar(67768036160140800LL, back);
    EXPECT_EQ(back.year, 2147483647);
    EXPECT_EQ(back.mon, 0);
    EXPECT_EQ(back.mday, 1);
    EXPECT_EQ(back.wday, 3);
}

TEST(LibcPosixTest, FormatsAllStrftimeSpecifiersAndHandlesOverflow)
{
    victorios::libc::CalendarTime tm { };
    victorios::libc::epochToCalendar(1797253505LL, tm); // 2026-12-14 13:05:05Z (Mon)

    char buf[128] { };
    const size_t n = victorios::libc::formatStrftime(
        buf, sizeof(buf), "%Y-%y-%m-%d %e %H:%I:%M:%S %p %a %b %j %w %u %Z %z %% %n%t", tm);
    EXPECT_GT(n, 0U);
    EXPECT_STREQ(buf, "2026-26-12-14 14 13:01:05:05 PM Mon Dec 348 1 1 UTC +0000 % \n\t");

    EXPECT_GT(victorios::libc::formatStrftime(buf, sizeof(buf), "%F %T %R %x %X %c %A %B %s %q", tm), 0U);

    char tiny[4] { };
    EXPECT_EQ(victorios::libc::formatStrftime(tiny, sizeof(tiny), "%Y-%m-%d", tm), 0U);
    EXPECT_EQ(victorios::libc::formatStrftime(nullptr, 10U, "%Y", tm), 0U);

    EXPECT_GT(victorios::libc::formatStrftime(buf, sizeof(buf), "%+4Y", tm), 0U);
    EXPECT_STREQ(buf, "2026");
    EXPECT_GT(victorios::libc::formatStrftime(buf, sizeof(buf), "%+5Y", tm), 0U);
    EXPECT_STREQ(buf, "+2026");
    EXPECT_GT(victorios::libc::formatStrftime(buf, sizeof(buf), "%+", tm), 0U);
    EXPECT_GT(victorios::libc::formatStrftime(buf, sizeof(buf), "%+3C", tm), 0U);
    EXPECT_STREQ(buf, "+20");
    EXPECT_GT(victorios::libc::formatStrftime(buf, sizeof(buf), "%+10F", tm), 0U);

    victorios::libc::CalendarTime tmNeg { };
    tmNeg.year = -2023;
    tmNeg.mon  = 0;
    tmNeg.mday = 1;
    tmNeg.hour = 0;
    tmNeg.min  = 0;
    tmNeg.sec  = 0;
    tmNeg.wday = 0;
    tmNeg.yday = 0;
    EXPECT_GT(victorios::libc::formatStrftime(buf, sizeof(buf), "%+4Y", tmNeg), 0U);
    EXPECT_STREQ(buf, "-123");
    EXPECT_GT(victorios::libc::formatStrftime(buf, sizeof(buf), "%+5Y", tmNeg), 0U);
    EXPECT_STREQ(buf, "-0123");
    EXPECT_GT(victorios::libc::formatStrftime(buf, sizeof(buf), "%+", tmNeg), 0U);

    EXPECT_GT(victorios::libc::formatStrftime(buf, sizeof(buf), "%+2y", tm), 0U);
    EXPECT_GT(victorios::libc::formatStrftime(buf, sizeof(buf), "%+3C", tm), 0U);
    EXPECT_GT(victorios::libc::formatStrftime(buf, sizeof(buf), "%+4G", tm), 0U);
    EXPECT_GT(victorios::libc::formatStrftime(buf, sizeof(buf), "%+2m", tm), 0U);
    EXPECT_GT(victorios::libc::formatStrftime(buf, sizeof(buf), "%+2d", tm), 0U);
    EXPECT_GT(victorios::libc::formatStrftime(buf, sizeof(buf), "%+2H", tm), 0U);
    EXPECT_GT(victorios::libc::formatStrftime(buf, sizeof(buf), "%+2M", tm), 0U);
    EXPECT_GT(victorios::libc::formatStrftime(buf, sizeof(buf), "%+2S", tm), 0U);
    EXPECT_GT(victorios::libc::formatStrftime(buf, sizeof(buf), "%+3j", tm), 0U);
}

TEST(LibcPosixTest, JoinsAndNormalizesPathsAndComputesSigMaskBits)
{
    char out[128] { };
    EXPECT_TRUE(victorios::libc::joinDirAndRelative("/tmp", "sub/a.txt", out, sizeof(out)));
    EXPECT_STREQ(out, "/tmp/sub/a.txt");
    EXPECT_TRUE(victorios::libc::joinDirAndRelative("/tmp/", "", out, sizeof(out)));
    EXPECT_STREQ(out, "/tmp/");
    EXPECT_FALSE(victorios::libc::joinDirAndRelative("", "a", out, sizeof(out)));

    EXPECT_TRUE(victorios::libc::normalizePath("../a/./b//c", "/tmp/sub", out, sizeof(out)));
    EXPECT_STREQ(out, "/tmp/a/b/c");
    EXPECT_TRUE(victorios::libc::normalizePath("/../../..", "/tmp", out, sizeof(out)));
    EXPECT_STREQ(out, "/");
    EXPECT_FALSE(victorios::libc::normalizePath("", "/tmp", out, sizeof(out)));

    EXPECT_EQ(victorios::libc::sigMaskBit(1), 1ULL);
    EXPECT_EQ(victorios::libc::sigMaskBit(10), 1ULL << 9U);
    EXPECT_EQ(victorios::libc::sigMaskBit(0), 0ULL);
    EXPECT_EQ(victorios::libc::sigMaskBit(65), 0ULL);
}

TEST(LibcPosixTest, ParsesPosixTzStringsWithOffsetsNamesAndRules)
{
    using victorios::libc::parseTzSpec;
    using victorios::libc::TzRule;

    TzRule utc { };
    EXPECT_TRUE(parseTzSpec("UTC0", utc));
    EXPECT_STREQ(utc.stdName, "UTC");
    EXPECT_EQ(utc.stdWestSec, 0LL);
    EXPECT_FALSE(utc.hasDst);
    EXPECT_TRUE(utc.valid);

    TzRule est { };
    EXPECT_TRUE(parseTzSpec("EST5", est));
    EXPECT_STREQ(est.stdName, "EST");
    EXPECT_EQ(est.stdWestSec, 18000LL);
    EXPECT_FALSE(est.hasDst);

    TzRule est5edt { };
    EXPECT_TRUE(parseTzSpec("EST5EDT,M3.2.0/2,M11.1.0/2", est5edt));
    EXPECT_STREQ(est5edt.stdName, "EST");
    EXPECT_STREQ(est5edt.dstName, "EDT");
    EXPECT_EQ(est5edt.stdWestSec, 18000LL);
    EXPECT_TRUE(est5edt.hasDst);
    EXPECT_EQ(est5edt.dstWestSec, 14400LL); // defaults to one hour ahead of standard
    EXPECT_EQ(est5edt.startKind, 2);
    EXPECT_EQ(est5edt.startA, 3);
    EXPECT_EQ(est5edt.startB, 2);
    EXPECT_EQ(est5edt.startC, 0);
    EXPECT_EQ(est5edt.startTimeSec, 7200LL);
    EXPECT_EQ(est5edt.endKind, 2);
    EXPECT_EQ(est5edt.endA, 11);

    TzRule quoted { };
    EXPECT_TRUE(parseTzSpec("<+03>-3<+04>,J60/0,J300/0", quoted));
    EXPECT_STREQ(quoted.stdName, "+03");
    EXPECT_EQ(quoted.stdWestSec, -10800LL);
    EXPECT_STREQ(quoted.dstName, "+04");
    EXPECT_EQ(quoted.dstWestSec, -14400LL);
    EXPECT_EQ(quoted.startKind, 0);
    EXPECT_EQ(quoted.startA, 60);
    EXPECT_EQ(quoted.endKind, 0);
    EXPECT_EQ(quoted.endA, 300);

    TzRule jan { };
    EXPECT_TRUE(parseTzSpec("AAA1BBB,J1,365", jan));
    EXPECT_EQ(jan.startKind, 0);
    EXPECT_EQ(jan.endKind, 1);
    EXPECT_EQ(jan.endA, 365);

    TzRule neg { };
    EXPECT_TRUE(parseTzSpec("<X-IY>-1:30:15", neg));
    EXPECT_STREQ(neg.stdName, "X-IY");
    EXPECT_EQ(neg.stdWestSec, -(3600LL + 1800LL + 15LL));

    TzRule bad1 { };
    EXPECT_FALSE(parseTzSpec("E5", bad1)); // name too short
    TzRule bad2 { };
    EXPECT_FALSE(parseTzSpec("EST", bad2)); // missing offset
    TzRule bad3 { };
    EXPECT_FALSE(parseTzSpec("EST5EDT,M13.1.0", bad3)); // month out of range
    TzRule bad4 { };
    EXPECT_FALSE(parseTzSpec("EST25", bad4)); // hour out of range
}

TEST(LibcPosixTest, ComputesDstTransitionsAndLocalOffsetsForTzRules)
{
    using victorios::libc::CalendarTime;
    using victorios::libc::parseTzSpec;
    using victorios::libc::tzLocalInfo;
    using victorios::libc::tzLocalToUtc;
    using victorios::libc::TzRule;
    using victorios::libc::tzTransitionUtc;

    TzRule est { };
    ASSERT_TRUE(parseTzSpec("EST5EDT,M3.2.0/2,M11.1.0/2", est));

    // 2026 DST starts 2026-03-08 02:00 EST = 07:00 UTC = epoch 1772953200.
    const int64_t startUtc = tzTransitionUtc(est, 2026LL, true);
    EXPECT_EQ(startUtc, 1772953200LL);
    // 2026 DST ends 2026-11-01 02:00 EDT = 06:00 UTC = epoch 1793512800.
    const int64_t endUtc = tzTransitionUtc(est, 2026LL, false);
    EXPECT_EQ(endUtc, 1793512800LL);

    int64_t east     = 0LL;
    const char* zone = nullptr;
    // Winter: standard time, UTC-5.
    EXPECT_FALSE(tzLocalInfo(est, 1767225600LL, east, zone)); // 2026-01-01 00:00:00Z
    EXPECT_EQ(east, -18000LL);
    EXPECT_STREQ(zone, "EST");
    // Summer: daylight time, UTC-4.
    EXPECT_TRUE(tzLocalInfo(est, 1782000000LL, east, zone)); // 2026-06-21 00:00:00Z
    EXPECT_EQ(east, -14400LL);
    EXPECT_STREQ(zone, "EDT");
    // One second before the start transition is still standard.
    EXPECT_FALSE(tzLocalInfo(est, startUtc - 1LL, east, zone));
    EXPECT_EQ(east, -18000LL);
    // At the start transition daylight begins.
    EXPECT_TRUE(tzLocalInfo(est, startUtc, east, zone));
    EXPECT_EQ(east, -14400LL);

    // Local-to-UTC conversion: 2026-06-21 12:00:00 EDT = 16:00:00Z.
    CalendarTime local { };
    local.year       = 126;
    local.mon        = 5;
    local.mday       = 21;
    local.hour       = 12;
    local.isdst      = -1;
    int64_t usedEast = 0LL;
    EXPECT_EQ(tzLocalToUtc(est, local, usedEast), 1782057600LL);
    EXPECT_EQ(usedEast, -14400LL);

    // Southern hemisphere style rule wraps across the year boundary.
    TzRule south { };
    ASSERT_TRUE(parseTzSpec("AEST-10AEDT,M10.1.0/2,M4.1.0/3", south));
    // January is daylight in the southern rule.
    EXPECT_TRUE(tzLocalInfo(south, 1767225600LL, east, zone));
    EXPECT_EQ(east, 39600LL); // AEDT = UTC+11
    EXPECT_STREQ(zone, "AEDT");
    // July is standard.
    EXPECT_FALSE(tzLocalInfo(south, 1782000000LL, east, zone));
    EXPECT_EQ(east, 36000LL); // AEST = UTC+10
    EXPECT_STREQ(zone, "AEST");
}

TEST(LibcPosixTest, FormatsZoneNameAndOffsetWithStrftime)
{
    victorios::libc::CalendarTime tm { };
    victorios::libc::epochToCalendar(1782057600LL, tm); // 2026-06-21 16:00:00Z
    tm.gmtoff = -14400L;
    (void)victorios::libc::strCpy(tm.zone, "EDT");
    char buf[64] { };
    const size_t n = victorios::libc::formatStrftime(buf, sizeof(buf), "%Z %z", tm);
    EXPECT_GT(n, 0U);
    EXPECT_STREQ(buf, "EDT -0400");
}

TEST(LibcPosixTest, StrftimeCoversAllCompositeAndIsoSpecifiers)
{
    victorios::libc::CalendarTime tm { };
    victorios::libc::epochToCalendar(1797253505LL, tm);
    char buf[128] { };
    EXPECT_GT(victorios::libc::formatStrftime(buf, sizeof(buf), "%D %x %r %U %W %V %G %g", tm), 0U);
    EXPECT_GT(victorios::libc::formatStrftime(buf, sizeof(buf), "%c", tm), 0U);
    EXPECT_GT(victorios::libc::formatStrftime(buf, sizeof(buf), "%+", tm), 0U);
    EXPECT_GT(victorios::libc::formatStrftime(buf, sizeof(buf), "%EY %OY %Ez", tm), 0U);
    EXPECT_GT(victorios::libc::formatStrftime(buf, sizeof(buf), "%Y-%m-%d", tm), 0U);
    victorios::libc::CalendarTime neg { };
    neg.year = -1900;
    neg.mon  = 0;
    neg.mday = 1;
    EXPECT_GT(victorios::libc::formatStrftime(buf, sizeof(buf), "%Y %F %C %j %w %u %G %V", neg), 0U);
}
