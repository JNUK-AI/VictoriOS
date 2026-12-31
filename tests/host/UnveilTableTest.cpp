#include "victorios/fs/UnveilTable.hpp"

#include <gtest/gtest.h>

namespace {

TEST(UnveilTableTest, CanonicalisesPathsAndEnforcesLockedSubtrees)
{
    char buf[victorios::fs::kMaxUnveilPathLen] {};
    size_t len = 0U;
    ASSERT_TRUE(
        victorios::fs::canonicaliseUnveilPath(victorios::types::StringView("/usr//share/./bosun/", 19U), buf, len));
    EXPECT_STREQ(buf, "/usr/share/bosun");
    EXPECT_EQ(len, 16U);
    EXPECT_FALSE(victorios::fs::canonicaliseUnveilPath(victorios::types::StringView("rel/path", 8U), buf, len));
    EXPECT_FALSE(victorios::fs::canonicaliseUnveilPath(victorios::types::StringView("/usr/../etc", 11U), buf, len));

    victorios::fs::UnveilTable tbl {};
    const uint8_t readOnly  = static_cast<uint8_t>(victorios::fs::UnveilRights::Read);
    const uint8_t readWrite = static_cast<uint8_t>(victorios::fs::UnveilRights::Read)
        | static_cast<uint8_t>(victorios::fs::UnveilRights::Write);

    ASSERT_TRUE(victorios::fs::addUnveilRule(tbl, victorios::types::StringView("/usr/share", 10U), readWrite));
    ASSERT_TRUE(victorios::fs::addUnveilRule(tbl, victorios::types::StringView("/usr/share", 10U), readOnly));
    victorios::fs::lockUnveilTable(tbl);

    EXPECT_FALSE(victorios::fs::addUnveilRule(tbl, victorios::types::StringView("/etc", 4U), readOnly));
    EXPECT_FALSE(victorios::fs::addUnveilRule(tbl, victorios::types::StringView("/usr/share", 10U), readWrite));
    EXPECT_TRUE(victorios::fs::checkUnveilAccess(
        tbl, victorios::types::StringView("/usr/share/os_spec.json", 23U), readOnly, 0U));
    EXPECT_FALSE(victorios::fs::checkUnveilAccess(
        tbl, victorios::types::StringView("/usr/share/os_spec.json", 23U), readWrite, 0U));
    EXPECT_FALSE(
        victorios::fs::checkUnveilAccess(tbl, victorios::types::StringView("/usr/share2/x", 13U), readOnly, 0U));
    EXPECT_FALSE(victorios::fs::checkUnveilAccess(tbl, victorios::types::StringView("/etc/shadow", 11U), readOnly, 0U));
    EXPECT_FALSE(victorios::fs::checkUnveilAccess(
        tbl, victorios::types::StringView("/usr/share/a", 12U), readOnly, victorios::fs::kMaxUnveilSymlinkDepth + 1U));
}

} // namespace
