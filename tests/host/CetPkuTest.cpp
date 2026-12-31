#include "victorios/arch/CetPkuMitigations.hpp"

#include <gtest/gtest.h>

namespace {

TEST(CetPkuTest, DetectsFeaturesAndGatesSpecCtrlAndCet)
{
    const victorios::arch::CpuMitigationCaps empty = victorios::arch::detectCpuMitigations(0U, 0U, 0U);
    EXPECT_FALSE(empty.cetShstk);
    EXPECT_FALSE(empty.cetIbt);
    EXPECT_FALSE(empty.pku);
    EXPECT_FALSE(empty.mdClear);
    EXPECT_FALSE(empty.ibrs);
    EXPECT_FALSE(empty.stibp);

    uint64_t cr4Mask = 99ULL;
    EXPECT_EQ(victorios::arch::buildCetConfig(empty, true, true, cr4Mask), 0ULL);
    EXPECT_EQ(cr4Mask, 0ULL);
    EXPECT_EQ(victorios::arch::computeSpecCtrlMsr(empty, true), 0ULL);

    const uint32_t ecx7                           = (1U << 3U) | (1U << 7U);
    const uint32_t edx7                           = (1U << 10U) | (1U << 20U) | (1U << 26U) | (1U << 27U);
    const victorios::arch::CpuMitigationCaps full = victorios::arch::detectCpuMitigations(0U, ecx7, edx7);
    EXPECT_TRUE(full.pku && full.cetShstk && full.mdClear && full.cetIbt && full.ibrs && full.stibp);
    EXPECT_EQ(victorios::arch::buildCetConfig(full, true, true, cr4Mask),
        victorios::arch::kCetMsrShstkEn | victorios::arch::kCetMsrEndbrEn);
    EXPECT_EQ(cr4Mask, victorios::arch::kCr4CetBit);
    EXPECT_EQ(victorios::arch::computeSpecCtrlMsr(full, true),
        victorios::arch::kSpecCtrlIbrs | victorios::arch::kSpecCtrlStibp);
    EXPECT_EQ(victorios::arch::computeSpecCtrlMsr(full, false), 0ULL);
}

TEST(CetPkuTest, UpdatesPkruWithoutCorruptingAdjacentKeys)
{
    uint32_t pkru = 0U;
    ASSERT_TRUE(victorios::arch::applyPkruKey(pkru, 3U, true, true));
    EXPECT_EQ((pkru >> 6U) & 0x3U, 0x3U);
    ASSERT_TRUE(victorios::arch::applyPkruKey(pkru, 4U, true, false));
    EXPECT_EQ((pkru >> 6U) & 0x3U, 0x3U);
    EXPECT_EQ((pkru >> 8U) & 0x3U, 0x1U);
    ASSERT_TRUE(victorios::arch::applyPkruKey(pkru, 3U, false, false));
    EXPECT_EQ((pkru >> 6U) & 0x3U, 0x0U);
    EXPECT_EQ((pkru >> 8U) & 0x3U, 0x1U);
    EXPECT_FALSE(victorios::arch::applyPkruKey(pkru, 16U, true, true));
}

} // namespace
