#include "bosun/BosunBriefing.hpp"

#include <gtest/gtest.h>
#include <string.h>

namespace {

TEST(BosunBriefingTest, FormatsRamTieredHardwareBriefingAndExplainsDenials)
{
    char buf[128] {};
    const bosun::HardwareBriefing low = bosun::buildHardwareBriefing(2048ULL, false, false, false, 512ULL);
    ASSERT_GT(bosun::formatBriefingText(low, buf, sizeof(buf)), 0U);
    EXPECT_NE(strstr(buf, "LLM=none"), nullptr);

    const bosun::HardwareBriefing mid = bosun::buildHardwareBriefing(3072ULL, true, false, true, 512ULL);
    ASSERT_GT(bosun::formatBriefingText(mid, buf, sizeof(buf)), 0U);
    EXPECT_NE(strstr(buf, "LLM=Qwen3.5-2B"), nullptr);

    const bosun::HardwareBriefing high = bosun::buildHardwareBriefing(4096ULL, true, true, true, 512ULL);
    ASSERT_GT(bosun::formatBriefingText(high, buf, sizeof(buf)), 0U);
    EXPECT_NE(strstr(buf, "LLM=Qwen3.5-4B"), nullptr);

    EXPECT_EQ(bosun::formatBriefingText(high, nullptr, 128U), 0U);
    EXPECT_FALSE(low.hasAesNi);
    EXPECT_FALSE(mid.hasAesNi);
    EXPECT_FALSE(high.hasAesNi);
    EXPECT_TRUE(bosun::probeCpuAesNi(1U << 25U));
    EXPECT_FALSE(bosun::probeCpuAesNi(0U));
    EXPECT_TRUE(bosun::withAesNi(low, true).hasAesNi);
    EXPECT_NE(bosun::explainSecurityDenial(0U), nullptr);
    EXPECT_NE(bosun::explainSecurityDenial(1U), nullptr);
    EXPECT_NE(bosun::explainSecurityDenial(2U), nullptr);
    EXPECT_NE(bosun::explainSecurityDenial(3U), nullptr);
    EXPECT_NE(bosun::explainSecurityDenial(4U), nullptr);
    EXPECT_NE(bosun::explainSecurityDenial(99U), nullptr);
}

} // namespace
