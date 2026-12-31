#include "victorios/mm/KernelHeap.hpp"

#include <array>
#include <cstdint>
#include <cstring>
#include <gtest/gtest.h>
#include <vector>

namespace {

using victorios::mm::HeapPageProvider;
using victorios::mm::KernelHeap;
using victorios::mm::kHeapAlignment;
using victorios::mm::kHeapPageSize;

struct MockHeapProvider {
    static constexpr size_t kMaxBackingPages = 4U;
    alignas(kHeapPageSize) std::array<uint8_t, kHeapPageSize * kMaxBackingPages> arena {};
    size_t mapped { 0U };
    bool failNext { false };

    uint64_t baseAddress() const noexcept
    {
        return static_cast<uint64_t>(reinterpret_cast<uintptr_t>(arena.data()));
    }

    bool mapHeapPage(uint64_t virtualAddress) noexcept
    {
        if (failNext || mapped >= kMaxBackingPages)
            return false;
        const uint64_t expected = baseAddress() + static_cast<uint64_t>(mapped) * kHeapPageSize;
        if (virtualAddress != expected)
            return false;
        ++mapped;
        return true;
    }
};

static_assert(HeapPageProvider<MockHeapProvider>);

} // namespace

TEST(KernelHeapTest, AllocatesSplitsCoalescesAndExpandsPages)
{
    MockHeapProvider provider;
    KernelHeap<MockHeapProvider> heap(provider);

    EXPECT_FALSE(heap.initialize(0ULL, 4U));
    EXPECT_FALSE(heap.initialize(provider.baseAddress() + 1U, 4U));
    EXPECT_FALSE(heap.initialize(provider.baseAddress(), 0U));

    ASSERT_TRUE(heap.initialize(provider.baseAddress(), MockHeapProvider::kMaxBackingPages));
    EXPECT_EQ(heap.mappedPages(), 1U);
    EXPECT_EQ(heap.allocate(0U), nullptr);

    void* a = heap.allocate(24U);
    void* b = heap.allocate(64U);
    ASSERT_NE(a, nullptr);
    ASSERT_NE(b, nullptr);
    std::memset(a, 0xA5, 24U);
    EXPECT_EQ(reinterpret_cast<uintptr_t>(a) % kHeapAlignment, 0U);
    EXPECT_EQ(reinterpret_cast<uintptr_t>(b) % kHeapAlignment, 0U);
    EXPECT_GE(heap.usedBytes(), 96U);

    // Force multi-page expansion.
    void* large = heap.allocate(5000U);
    ASSERT_NE(large, nullptr);
    EXPECT_GE(heap.mappedPages(), 2U);

    EXPECT_TRUE(heap.deallocate(a));
    const auto* scrubbed = static_cast<const uint8_t*>(a);
    for (size_t i = 0U; i < 24U; ++i)
        EXPECT_EQ(scrubbed[i], 0U);
    EXPECT_FALSE(heap.deallocate(a));
    EXPECT_TRUE(heap.deallocate(b));
    EXPECT_TRUE(heap.deallocate(large));
    EXPECT_EQ(heap.usedBytes(), 0U);

    // Reallocate a large block across coalesced free pages.
    void* reused = heap.allocate(6000U);
    ASSERT_NE(reused, nullptr);
    EXPECT_TRUE(heap.deallocate(reused));

    // Exhaust heap capacity.
    EXPECT_EQ(heap.allocate(32768U), nullptr);
    EXPECT_FALSE(heap.deallocate(nullptr));
    EXPECT_FALSE(heap.deallocate(&provider));
}

TEST(KernelHeapTest, FreelistMaskingQuarantineAndRandomSlot)
{
    const uint64_t ptr    = 0xFFFFFFFF81002000ULL;
    const uint64_t secret = 0xDEADBEEFCAFEBABEULL;
    const uint64_t slot   = 0xFFFFFFFF81001000ULL;
    const uint64_t masked = victorios::mm::maskFreelistPtr(ptr, secret, slot);
    EXPECT_NE(masked, ptr);
    EXPECT_EQ(victorios::mm::maskFreelistPtr(masked, secret, slot), ptr);

    victorios::mm::HeapQuarantineRing ring {};
    uint64_t evicted = 0ULL;
    EXPECT_FALSE(victorios::mm::quarantinePush(ring, 0ULL, evicted));
    EXPECT_FALSE(victorios::mm::quarantineDrain(ring, evicted));
    for (size_t i = 1U; i <= victorios::mm::kHeapQuarantineCapacity; ++i) {
        ASSERT_TRUE(victorios::mm::quarantinePush(ring, static_cast<uint64_t>(i * 0x100U), evicted));
        EXPECT_EQ(evicted, 0ULL);
    }
    ASSERT_TRUE(victorios::mm::quarantinePush(ring, 0x9999ULL, evicted));
    EXPECT_EQ(evicted, 0x100ULL);
    EXPECT_EQ(victorios::mm::selectRandomSlot(42ULL, 0U), 0U);
    EXPECT_LT(victorios::mm::selectRandomSlot(42ULL, 5U), 5U);
}

TEST(KernelHeapTest, AllocateOwnedAndCreateUniqueManageLifetimesAutomatically)
{
    MockHeapProvider provider;
    KernelHeap<MockHeapProvider> heap(provider);
    ASSERT_TRUE(heap.initialize(provider.baseAddress(), MockHeapProvider::kMaxBackingPages));

    {
        auto rawOwned = heap.allocateOwned(48U);
        ASSERT_TRUE(static_cast<bool>(rawOwned));
        EXPECT_GE(heap.usedBytes(), 48U);

        auto movedOwned = victorios::types::move(rawOwned);
        EXPECT_FALSE(static_cast<bool>(rawOwned));
        EXPECT_TRUE(static_cast<bool>(movedOwned));

        void* leaked = movedOwned.release();
        ASSERT_NE(leaked, nullptr);
        EXPECT_TRUE(heap.deallocate(leaked));
    }
    EXPECT_EQ(heap.usedBytes(), 0U);

    EXPECT_FALSE(static_cast<bool>(heap.allocateOwned(0U)));

    int destructorCalls = 0;
    struct TrackedNode {
        uint64_t magic;
        int* destroyed;
        TrackedNode(uint64_t m, int* d) noexcept
            : magic(m)
            , destroyed(d)
        {
        }
        ~TrackedNode() noexcept
        {
            if (destroyed != nullptr)
                ++(*destroyed);
        }
    };

    {
        auto node = heap.createUnique<TrackedNode>(0x123456789ABCDEF0ULL, &destructorCalls);
        ASSERT_TRUE(static_cast<bool>(node));
        EXPECT_EQ(node->magic, 0x123456789ABCDEF0ULL);
        EXPECT_GE(heap.usedBytes(), sizeof(TrackedNode));
        EXPECT_EQ(destructorCalls, 0);
    }
    EXPECT_EQ(destructorCalls, 1);
    EXPECT_EQ(heap.usedBytes(), 0U);

    // Exhaust heap capacity with createUnique.
    provider.failNext = true;
    auto largeOwned   = heap.createUnique<std::array<uint8_t, 8192U>>();
    EXPECT_FALSE(static_cast<bool>(largeOwned));
    EXPECT_EQ(heap.usedBytes(), 0U);
}
