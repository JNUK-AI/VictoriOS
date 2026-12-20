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
