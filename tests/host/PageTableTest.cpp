#include "victorios/mm/PageTable.hpp"

#include <array>
#include <cstring>
#include <gtest/gtest.h>
#include <vector>

namespace {

using namespace victorios::mm;

struct MockPageBackend {
    static constexpr size_t kMaxFrames = 32U;
    std::vector<std::array<uint8_t, kPageSize4K>> frames { kMaxFrames };
    std::vector<bool> used { std::vector<bool>(kMaxFrames, false) };
    size_t nextIndex { 1U };
    size_t allocLimit { kMaxFrames };
    size_t liveFrames { 0U };

    uint64_t allocateZeroedFrame() noexcept
    {
        if (nextIndex >= allocLimit)
            return 0ULL;
        frames[nextIndex].fill(0U);
        used[nextIndex] = true;
        ++liveFrames;
        const uint64_t phys = static_cast<uint64_t>(nextIndex) * kPageSize4K;
        ++nextIndex;
        return phys;
    }

    bool freeFrame(uint64_t phys) noexcept
    {
        const size_t idx = static_cast<size_t>(phys / kPageSize4K);
        if (idx == 0U || idx >= frames.size() || !used[idx])
            return false;
        used[idx] = false;
        --liveFrames;
        return true;
    }

    void* physToVirt(uint64_t phys) noexcept
    {
        const size_t idx = static_cast<size_t>(phys / kPageSize4K);
        if (idx >= frames.size())
            return nullptr;
        return frames[idx].data();
    }
};

static_assert(PageFrameBackend<MockPageBackend>);

} // namespace

TEST(PageTableTest, MapsTranslatesAndUnmaps4KAnd2MPages)
{
    MockPageBackend backend;
    const uint64_t pml4 = backend.allocateZeroedFrame();
    PageTableMapper<MockPageBackend> mapper(backend);

    constexpr uint64_t kVirt = 0xFFFFFFFF80004000ULL;
    constexpr uint64_t kPhys = 0x0000000004004000ULL;
    ASSERT_TRUE(mapper.mapPage4K(pml4, kVirt, kPhys, kFlagWritable | kFlagNoExecute));

    uint64_t outPhys = 0ULL;
    uint64_t outFlags = 0ULL;
    ASSERT_TRUE(mapper.translate(pml4, kVirt + 0x123ULL, outPhys, outFlags));
    EXPECT_EQ(outPhys, kPhys + 0x123ULL);
    EXPECT_NE(outFlags & kFlagPresent, 0ULL);
    EXPECT_NE(outFlags & kFlagWritable, 0ULL);
    EXPECT_NE(outFlags & kFlagNoExecute, 0ULL);

    constexpr uint64_t kHugeVirt = kHhdmBase + 0x200000ULL;
    constexpr uint64_t kHugePhys = 0x0000000000200000ULL;
    ASSERT_TRUE(mapper.mapPage2M(pml4, kHugeVirt, kHugePhys, kFlagWritable | kFlagCacheDisable | kFlagWriteThrough));
    ASSERT_TRUE(mapper.translate(pml4, kHugeVirt + 0x12345ULL, outPhys, outFlags));
    EXPECT_EQ(outPhys, kHugePhys + 0x12345ULL);
    EXPECT_NE(outFlags & kFlagHugePage, 0ULL);
    EXPECT_NE(outFlags & kFlagCacheDisable, 0ULL);

    EXPECT_TRUE(mapper.unmapPage4K(pml4, kVirt));
    EXPECT_FALSE(mapper.unmapPage4K(pml4, kVirt));
    EXPECT_FALSE(mapper.translate(pml4, kVirt, outPhys, outFlags));
}

TEST(PageTableTest, RejectsBadAlignmentsExhaustionAndDropsRootEntry)
{
    MockPageBackend backend;
    const uint64_t pml4 = backend.allocateZeroedFrame();
    PageTableMapper<MockPageBackend> mapper(backend);

    EXPECT_FALSE(mapper.mapPage4K(0ULL, 0x1000ULL, 0x1000ULL, kFlagPresent));
    EXPECT_FALSE(mapper.mapPage4K(pml4, 0x1001ULL, 0x1000ULL, kFlagPresent));
    EXPECT_FALSE(mapper.mapPage2M(pml4, 0x1000ULL, 0x200000ULL, kFlagPresent));
    EXPECT_FALSE(mapper.unmapPage4K(pml4, 0x1001ULL));

    ASSERT_TRUE(mapper.mapPage4K(pml4, 0x400000ULL, 0x400000ULL, kFlagUser));
    uint64_t outPhys = 0ULL;
    uint64_t outFlags = 0ULL;
    EXPECT_TRUE(mapper.translate(pml4, 0x400000ULL, outPhys, outFlags));
    EXPECT_NE(outFlags & kFlagUser, 0ULL);

    mapper.clearRootEntry(pml4, 0U);
    EXPECT_FALSE(mapper.translate(pml4, 0x400000ULL, outPhys, outFlags));

    backend.allocLimit = backend.nextIndex;
    EXPECT_FALSE(mapper.mapPage4K(pml4, 0xFFFF900000000000ULL, 0x200000ULL, kFlagPresent));

    EXPECT_FALSE(mapper.destroyLowerHalf(0ULL, 256U, 0ULL, 0ULL));
    EXPECT_TRUE(mapper.destroyLowerHalf(pml4, 256U, 0ULL, 0ULL));

    MockPageBackend cleanBackend;
    const uint64_t cleanPml4 = cleanBackend.allocateZeroedFrame();
    PageTableMapper<MockPageBackend> cleanMapper(cleanBackend);
    ASSERT_TRUE(cleanMapper.mapPage4K(cleanPml4, 0x400000ULL, cleanBackend.allocateZeroedFrame(), kFlagUser));
    ASSERT_TRUE(cleanMapper.mapPage4K(cleanPml4, 0x401000ULL, cleanBackend.allocateZeroedFrame(), kFlagUser));
    EXPECT_TRUE(cleanMapper.destroyLowerHalf(cleanPml4, 256U, 0x401000ULL, 0x402000ULL));
    EXPECT_EQ(cleanBackend.liveFrames, 1U);

    MockPageBackend updBackend;
    const uint64_t updPml4 = updBackend.allocateZeroedFrame();
    PageTableMapper<MockPageBackend> updMapper(updBackend);
    const uint64_t f0 = updBackend.allocateZeroedFrame();
    const uint64_t f1 = updBackend.allocateZeroedFrame();
    ASSERT_TRUE(updMapper.mapPage4K(updPml4, 0x400000ULL, f0, kFlagUser | kFlagCow | kFlagNoExecute));
    ASSERT_TRUE(updMapper.mapPage2M(updPml4, 0x600000ULL, 0x200000ULL, kFlagUser));

    EXPECT_FALSE(updMapper.updateLeaf4K(0ULL, 0x400000ULL, f1, kFlagUser));
    EXPECT_FALSE(updMapper.updateLeaf4K(updPml4, 0x400001ULL, f1, kFlagUser));
    EXPECT_FALSE(updMapper.updateLeaf4K(updPml4, 0x400000ULL, f1 + 1U, kFlagUser));
    EXPECT_FALSE(updMapper.updateLeaf4K(updPml4, 0x8000000000ULL, f1, kFlagUser));
    EXPECT_FALSE(updMapper.updateLeaf4K(updPml4, 0x40000000ULL, f1, kFlagUser));
    EXPECT_FALSE(updMapper.updateLeaf4K(updPml4, 0x600000ULL, f1, kFlagUser));
    EXPECT_FALSE(updMapper.updateLeaf4K(updPml4, 0x401000ULL, f1, kFlagUser));

    EXPECT_TRUE(updMapper.updateLeaf4K(updPml4, 0x400000ULL, f1, kFlagUser | kFlagWritable | kFlagNoExecute));
    EXPECT_TRUE(updMapper.translate(updPml4, 0x400000ULL, outPhys, outFlags));
    EXPECT_EQ(outPhys, f1);
    EXPECT_NE(outFlags & kFlagWritable, 0ULL);
    EXPECT_EQ(outFlags & kFlagCow, 0ULL);
}
