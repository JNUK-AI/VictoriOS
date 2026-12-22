#include "victorios/libc/SyslogOps.hpp"

#include <cstring>
#include <gtest/gtest.h>
#include <syslog.h>

using namespace victorios::libc;

TEST(SyslogOpsTest, MaskAllowsOnlySetPriorities)
{
    EXPECT_TRUE(syslogMaskAllows(0xFF, LOG_INFO));
    EXPECT_TRUE(syslogMaskAllows(0xFF, LOG_DEBUG));
    EXPECT_FALSE(syslogMaskAllows(LOG_MASK(LOG_INFO), LOG_DEBUG));
    EXPECT_TRUE(syslogMaskAllows(LOG_MASK(LOG_ERR) | LOG_MASK(LOG_WARNING), LOG_ERR));
    EXPECT_FALSE(syslogMaskAllows(0, LOG_EMERG));
    // Facility bits do not affect the mask check.
    EXPECT_TRUE(syslogMaskAllows(LOG_MASK(LOG_INFO), LOG_LOCAL0 | LOG_INFO));
}

TEST(SyslogOpsTest, FormatsRfc3164Line)
{
    char buf[kSyslogLineMax] { };
    const size_t n = formatSyslogLine(buf, sizeof(buf), LOG_USER | LOG_INFO, 3, 5, 9, 7, 42,
        "myapp", 1234, true, "hello world");
    ASSERT_GT(n, 0U);
    EXPECT_STREQ(buf, "<14>Mar  5 09:07:42 myapp[1234]: hello world");
    EXPECT_EQ(n, std::strlen(buf));
}

TEST(SyslogOpsTest, OmitsPidAndIdentWhenNotRequested)
{
    char buf[kSyslogLineMax] { };
    const size_t n = formatSyslogLine(buf, sizeof(buf), LOG_ERR, 12, 31, 23, 59, 60, "", 0, false, "boom");
    ASSERT_GT(n, 0U);
    EXPECT_STREQ(buf, "<3>Dec 31 23:59:60: boom");
}

TEST(SyslogOpsTest, RejectsBadInputAndOverflow)
{
    char buf[8] { };
    EXPECT_EQ(formatSyslogLine(nullptr, sizeof(buf), LOG_INFO, 1, 1, 0, 0, 0, "x", 1, false, "m"), 0U);
    EXPECT_EQ(formatSyslogLine(buf, sizeof(buf), LOG_INFO, 1, 1, 0, 0, 0, "x", 1, false, nullptr), 0U);
    char tiny[12] { };
    EXPECT_EQ(formatSyslogLine(tiny, sizeof(tiny), LOG_INFO, 1, 1, 0, 0, 0, "ident", 1, true,
                  "a message that will not fit at all"),
        0U);
    EXPECT_EQ(std::strcmp(syslogMonthLabel(0), "???"), 0);
    EXPECT_EQ(std::strcmp(syslogMonthLabel(13), "???"), 0);
    EXPECT_EQ(std::strcmp(syslogMonthLabel(1), "Jan"), 0);
}

TEST(SyslogOpsTest, CoversAllMonthsTagsAndTruncationBounds)
{
    const char* expected[12] = {
        "Jan", "Feb", "Mar", "Apr", "May", "Jun",
        "Jul", "Aug", "Sep", "Oct", "Nov", "Dec"
    };
    for (int mon = 1; mon <= 12; ++mon)
        EXPECT_STREQ(syslogMonthLabel(mon), expected[mon - 1]);
    EXPECT_STREQ(syslogMonthLabel(-1), "???");
    EXPECT_STREQ(syslogMonthLabel(0), "???");
    EXPECT_STREQ(syslogMonthLabel(13), "???");

    char full[kSyslogLineMax] { };
    // PID-only tag (ident == nullptr).
    const size_t pidOnlyLen = formatSyslogLine(full, sizeof(full), LOG_INFO, 1, 2, 3, 4, 5,
        nullptr, 42, true, "ok");
    ASSERT_GT(pidOnlyLen, 0U);
    EXPECT_STREQ(full, "<6>Jan  2 03:04:05 [42]: ok");

    // Ident-only tag (withPid == false).
    const size_t identOnlyLen = formatSyslogLine(full, sizeof(full), LOG_INFO, 1, 2, 3, 4, 5,
        "svc", 42, false, "ok");
    ASSERT_GT(identOnlyLen, 0U);
    EXPECT_STREQ(full, "<6>Jan  2 03:04:05 svc: ok");

    // Exercise every single truncation point for both tagged and untagged lines.
    const size_t taggedLen = formatSyslogLine(full, sizeof(full), LOG_USER | LOG_INFO, 10, 11, 12,
        13, 14, "app", 99, true, "msg");
    ASSERT_GT(taggedLen, 0U);
    for (size_t cap = 0U; cap <= taggedLen; ++cap) {
        char trunc[kSyslogLineMax] { };
        EXPECT_EQ(formatSyslogLine(trunc, cap, LOG_USER | LOG_INFO, 10, 11, 12, 13, 14,
                      "app", 99, true, "msg"),
            0U);
    }
    char exact[kSyslogLineMax] { };
    EXPECT_EQ(formatSyslogLine(exact, taggedLen + 1U, LOG_USER | LOG_INFO, 10, 11, 12, 13, 14,
                  "app", 99, true, "msg"),
        taggedLen);

    const size_t untaggedLen = formatSyslogLine(full, sizeof(full), LOG_ERR, 2, 3, 4, 5, 6,
        "", 0, false, "m");
    ASSERT_GT(untaggedLen, 0U);
    for (size_t cap = 0U; cap <= untaggedLen; ++cap) {
        char trunc[kSyslogLineMax] { };
        EXPECT_EQ(formatSyslogLine(trunc, cap, LOG_ERR, 2, 3, 4, 5, 6, "", 0, false, "m"), 0U);
    }
    EXPECT_EQ(formatSyslogLine(exact, untaggedLen + 1U, LOG_ERR, 2, 3, 4, 5, 6, "", 0, false, "m"),
        untaggedLen);
}
