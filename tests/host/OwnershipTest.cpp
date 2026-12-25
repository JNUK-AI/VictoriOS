#include "victorios/types/Ownership.hpp"

#include <cstddef>
#include <cstdint>
#include <gtest/gtest.h>
#include <type_traits>

namespace {

using victorios::types::exchange;
using victorios::types::forward;
using victorios::types::makeScopeExit;
using victorios::types::move;
using victorios::types::NotNull;
using victorios::types::OwnedResource;
using victorios::types::PlacementTag;
using victorios::types::PointerType;
using victorios::types::ScopeExit;
using victorios::types::UniquePtr;

struct SampleObject {
    int value { 0 };
    int extra { 0 };
};

struct StatelessIntDeleter {
    static inline int calls { 0 };

    void operator()(int* ptr) const noexcept
    {
        if (ptr != nullptr)
            ++calls;
    }
};

struct TrackingObjDeleter {
    int* count { nullptr };
    int lastValue { 0 };

    void operator()(SampleObject* obj) noexcept
    {
        if (count != nullptr)
            ++(*count);
        if (obj != nullptr)
            lastValue = obj->value;
    }
};

struct TrackingVoidDeleter {
    int* count { nullptr };

    void operator()(void* ptr) noexcept
    {
        if (ptr != nullptr && count != nullptr)
            ++(*count);
    }
};

struct StatelessHandleDeleter {
    void operator()(uint64_t) const noexcept { }
};

struct TrackingHandleDeleter {
    int* releases { nullptr };
    uint64_t lastHandle { 0ULL };

    void operator()(uint64_t handle) noexcept
    {
        if (releases != nullptr)
            ++(*releases);
        lastHandle = handle;
    }
};

struct ExitCallback {
    int* hits { nullptr };

    void operator()() const noexcept
    {
        if (hits != nullptr)
            ++(*hits);
    }
};

template <typename T> int classifyValueCategory(T&& arg) noexcept
{
    auto consume     = [](int&) { return 1; };
    auto consumeRval = [](int&&) { return 2; };
    if constexpr (std::is_lvalue_reference_v<T>)
        return consume(forward<T>(arg));
    else
        return consumeRval(forward<T>(arg));
}

static_assert(PointerType<int*>);
static_assert(PointerType<const void*>);
static_assert(!PointerType<int>);

static_assert(!std::is_copy_constructible_v<UniquePtr<int, StatelessIntDeleter>>);
static_assert(!std::is_copy_assignable_v<UniquePtr<int, StatelessIntDeleter>>);
static_assert(std::is_move_constructible_v<UniquePtr<int, StatelessIntDeleter>>);
static_assert(std::is_move_assignable_v<UniquePtr<int, StatelessIntDeleter>>);
static_assert(sizeof(UniquePtr<int, StatelessIntDeleter>) == sizeof(int*));

static_assert(!std::is_copy_constructible_v<OwnedResource<uint64_t, StatelessHandleDeleter, 0ULL>>);
static_assert(!std::is_copy_assignable_v<OwnedResource<uint64_t, StatelessHandleDeleter, 0ULL>>);
static_assert(sizeof(OwnedResource<uint64_t, StatelessHandleDeleter, 0ULL>) == sizeof(uint64_t));

static_assert(!std::is_default_constructible_v<NotNull<int*>>);
static_assert(!std::is_constructible_v<NotNull<int*>, decltype(nullptr)>);
static_assert(!std::is_assignable_v<NotNull<int*>&, decltype(nullptr)>);
static_assert(std::is_copy_constructible_v<NotNull<int*>>);

static_assert(!std::is_copy_constructible_v<ScopeExit<ExitCallback>>);
static_assert(!std::is_copy_assignable_v<ScopeExit<ExitCallback>>);
static_assert(std::is_move_constructible_v<ScopeExit<ExitCallback>>);
static_assert(!std::is_move_assignable_v<ScopeExit<ExitCallback>>);

} // namespace

TEST(OwnershipTest, MoveForwardAndExchangeWorkFreestanding)
{
    int x = 10;
    EXPECT_EQ(classifyValueCategory(x), 1);
    EXPECT_EQ(classifyValueCategory(move(x)), 2);

    const int previous = exchange(x, 42);
    EXPECT_EQ(previous, 10);
    EXPECT_EQ(x, 42);
}

TEST(OwnershipTest, UniquePtrEnforcesExclusiveOwnershipAndDeleterInvocation)
{
    StatelessIntDeleter::calls = 0;
    int statelessTarget        = 7;
    {
        UniquePtr<int, StatelessIntDeleter> ptr(&statelessTarget);
        EXPECT_TRUE(static_cast<bool>(ptr));
        EXPECT_EQ(*ptr, 7);
    }
    EXPECT_EQ(StatelessIntDeleter::calls, 1);

    int deletes = 0;
    SampleObject first { 11, 22 };
    SampleObject second { 33, 44 };
    {
        UniquePtr<SampleObject, TrackingObjDeleter> empty;
        EXPECT_FALSE(static_cast<bool>(empty));
        EXPECT_EQ(empty.get(), nullptr);

        UniquePtr<SampleObject, TrackingObjDeleter> owner(&first, TrackingObjDeleter { &deletes, 0 });
        EXPECT_TRUE(static_cast<bool>(owner));
        EXPECT_EQ(owner->value, 11);
        EXPECT_EQ((*owner).extra, 22);

        auto moved(move(owner));
        EXPECT_FALSE(static_cast<bool>(owner));
        ASSERT_EQ(moved.get(), &first);

        empty = move(moved);
        EXPECT_FALSE(static_cast<bool>(moved));
        ASSERT_EQ(empty.get(), &first);

        auto& selfAlias = empty;
        empty           = move(selfAlias);
        ASSERT_EQ(empty.get(), &first);

        empty.reset(&second);
        EXPECT_EQ(deletes, 1);
        EXPECT_EQ(empty.deleter().lastValue, 11);

        const auto& constEmpty = empty;
        EXPECT_EQ(constEmpty.deleter().lastValue, 11);

        SampleObject* released = empty.release();
        EXPECT_EQ(released, &second);
        EXPECT_FALSE(static_cast<bool>(empty));
    }
    EXPECT_EQ(deletes, 1);

    int voidDeletes = 0;
    uint8_t rawByte = 0x5AU;
    {
        UniquePtr<void, TrackingVoidDeleter> voidOwner(&rawByte, TrackingVoidDeleter { &voidDeletes });
        EXPECT_TRUE(static_cast<bool>(voidOwner));
        EXPECT_EQ(voidOwner.get(), &rawByte);
        voidOwner.reset();
        EXPECT_FALSE(static_cast<bool>(voidOwner));
        EXPECT_EQ(voidDeletes, 1);
    }
}

TEST(OwnershipTest, OwnedResourceManagesNonPointerHandles)
{
    int releases = 0;
    {
        OwnedResource<uint64_t, TrackingHandleDeleter, 0ULL> defaultOwned(99ULL);
        (void)defaultOwned.release();

        OwnedResource<uint64_t, TrackingHandleDeleter, 0ULL> empty;
        EXPECT_FALSE(static_cast<bool>(empty));
        EXPECT_EQ(empty.get(), 0ULL);

        OwnedResource<uint64_t, TrackingHandleDeleter, 0ULL> first(
            0x1000ULL, TrackingHandleDeleter { &releases, 0ULL });
        EXPECT_TRUE(static_cast<bool>(first));
        EXPECT_EQ(first.get(), 0x1000ULL);

        auto moved(move(first));
        EXPECT_FALSE(static_cast<bool>(first));
        EXPECT_EQ(moved.get(), 0x1000ULL);

        empty = move(moved);
        EXPECT_FALSE(static_cast<bool>(moved));
        EXPECT_EQ(empty.get(), 0x1000ULL);

        auto& selfAlias = empty;
        empty           = move(selfAlias);
        EXPECT_EQ(empty.get(), 0x1000ULL);

        empty.reset(0x2000ULL);
        EXPECT_EQ(releases, 1);
        EXPECT_EQ(empty.deleter().lastHandle, 0x1000ULL);

        const auto& constOwned = empty;
        EXPECT_EQ(constOwned.deleter().lastHandle, 0x1000ULL);

        const uint64_t released = empty.release();
        EXPECT_EQ(released, 0x2000ULL);
        EXPECT_FALSE(static_cast<bool>(empty));
    }
    EXPECT_EQ(releases, 1);
}

TEST(OwnershipTest, NotNullScopeExitAndTaggedPlacementNewBehaveAsSpecified)
{
    SampleObject target { 5, 9 };
    NotNull<SampleObject*> nn(target);
    EXPECT_EQ(nn.get(), &target);
    EXPECT_EQ(nn->value, 5);
    EXPECT_EQ((*nn).extra, 9);

    auto assumed = NotNull<void*>::assumeNonNull(&target);
    EXPECT_EQ(assumed.get(), &target);

    int hits = 0;
    {
        auto guard = makeScopeExit([&]() noexcept { ++hits; });
        EXPECT_TRUE(guard.active());
        auto movedGuard(move(guard));
        EXPECT_FALSE(guard.active());
        EXPECT_TRUE(movedGuard.active());
    }
    EXPECT_EQ(hits, 1);

    {
        auto dismissed = makeScopeExit([&]() noexcept { ++hits; });
        dismissed.dismiss();
        EXPECT_FALSE(dismissed.active());
    }
    EXPECT_EQ(hits, 1);

    alignas(SampleObject) uint8_t rawStorage[sizeof(SampleObject)] { };
    SampleObject* constructed = new (rawStorage, PlacementTag { }) SampleObject { 77, 88 };
    ASSERT_NE(constructed, nullptr);
    EXPECT_EQ(constructed->value, 77);
    EXPECT_EQ(constructed->extra, 88);
    constructed->~SampleObject();
}
