#include "victorios/types/Freestanding.hpp"

#include <gtest/gtest.h>
#include <string>
#include <vector>

using victorios::types::SameAs;
using victorios::types::Span;
using victorios::types::StringView;

static_assert(SameAs<int, int>);
static_assert(!SameAs<int, unsigned int>);

TEST(FreestandingTypesTest, SpanHandlesArraysVectorsAndSubspans)
{
    Span<const uint8_t> empty;
    EXPECT_TRUE(empty.empty());
    EXPECT_EQ(empty.size(), 0U);
    EXPECT_EQ(empty.data(), nullptr);

    const uint8_t raw[] = { 10U, 20U, 30U, 40U };
    Span<const uint8_t> fromArray(raw);
    EXPECT_FALSE(fromArray.empty());
    EXPECT_EQ(fromArray.size(), 4U);
    EXPECT_EQ(fromArray[2], 30U);

    const std::vector<uint8_t> vec { 1U, 2U, 3U, 4U, 5U };
    Span<const uint8_t> fromVec(vec);
    EXPECT_EQ(fromVec.size(), 5U);

    const auto sub = fromVec.subspan(2U, 2U);
    EXPECT_EQ(sub.size(), 2U);
    EXPECT_EQ(sub[0], 3U);
    EXPECT_EQ(sub[1], 4U);

    const auto clamped = fromVec.subspan(3U, 99U);
    EXPECT_EQ(clamped.size(), 2U);
    EXPECT_EQ(clamped[1], 5U);

    EXPECT_TRUE(fromVec.subspan(10U, 2U).empty());
}

TEST(FreestandingTypesTest, StringViewHandlesLiteralsExplicitLengthsAndIteration)
{
    StringView empty;
    EXPECT_TRUE(empty.empty());
    EXPECT_EQ(empty.size(), 0U);

    const char* runtimeNull = nullptr;
    StringView fromNull(runtimeNull);
    EXPECT_TRUE(fromNull.empty());

    constexpr StringView kHello("victorios");
    static_assert(kHello.size() == 9U);
    EXPECT_EQ(kHello[0], 'v');

    std::string collected;
    for (char ch : kHello)
        collected.push_back(ch);
    EXPECT_EQ(collected, "victorios");

    const StringView partial("abcdef", 3U);
    EXPECT_EQ(partial.size(), 3U);
    EXPECT_EQ(partial[2], 'c');
}
