#include "herald_app/CpuHeraldEngine.hpp"

#include <gtest/gtest.h>

namespace {

TEST(CpuHeraldEngineTest, SelectsQwen35TierByRamAndValidatesSchema)
{
    EXPECT_EQ(herald_app::selectModelForRamMb(2048ULL), herald_app::ModelTier::None);
    EXPECT_EQ(herald_app::selectModelForRamMb(3071ULL), herald_app::ModelTier::None);
    EXPECT_EQ(herald_app::selectModelForRamMb(3072ULL), herald_app::ModelTier::Qwen35_2B);
    EXPECT_EQ(herald_app::selectModelForRamMb(4095ULL), herald_app::ModelTier::Qwen35_2B);
    EXPECT_EQ(herald_app::selectModelForRamMb(4096ULL), herald_app::ModelTier::Qwen35_4B);

    const herald_app::CpuHeraldEngine portable(herald_app::CpuHeraldConfig { 3072ULL, 1U, false });
    EXPECT_EQ(portable.modelTier(), herald_app::ModelTier::Qwen35_2B);
    EXPECT_EQ(portable.profileName(), "generic");

    const std::string_view schema
        = R"({"type":"object","properties":{"posture":{"type":"string","enum":["workstation","internet_service"]}},"required":["posture"],"additionalProperties":false})";
    EXPECT_TRUE(portable.generateConstrained(schema, R"({"posture":"internet_service"})"));
    EXPECT_FALSE(portable.generateConstrained(schema, R"({"posture":"invalid"})"));
    EXPECT_FALSE(portable.generateConstrained("{bad", "{}"));
}

} // namespace
