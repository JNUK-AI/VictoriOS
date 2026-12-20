#include "victorios/libc/SearchOps.hpp"

#include <cstring>
#include <gtest/gtest.h>
#include <string>

using victorios::libc::SearchHashTable;
using victorios::libc::SearchTree;
using victorios::libc::TwalkAction;

namespace {

int strCmp(const void* a, const void* b)
{
    return std::strcmp(static_cast<const char*>(a), static_cast<const char*>(b));
}

uint64_t strHash(const void* key)
{
    return victorios::libc::searchHashStr(key);
}

} // namespace

TEST(SearchOpsTest, HashTableInsertFindAndDelete)
{
    SearchHashTable t { };
    t.hash = &strHash;
    t.cmp = &strCmp;
    bool found = false;
    EXPECT_GE(victorios::libc::searchHashInsert(t, "alpha", reinterpret_cast<void*>(1), found), 0);
    EXPECT_FALSE(found);
    EXPECT_GE(victorios::libc::searchHashInsert(t, "beta", reinterpret_cast<void*>(2), found), 0);
    EXPECT_GE(victorios::libc::searchHashInsert(t, "gamma", reinterpret_cast<void*>(3), found), 0);
    EXPECT_EQ(t.count, 3U);

    EXPECT_EQ(victorios::libc::searchHashFind(t, "beta"), reinterpret_cast<void*>(2));
    EXPECT_EQ(victorios::libc::searchHashFind(t, "missing"), nullptr);

    // Re-inserting an existing key replaces the payload.
    EXPECT_GE(victorios::libc::searchHashInsert(t, "beta", reinterpret_cast<void*>(22), found), 0);
    EXPECT_TRUE(found);
    EXPECT_EQ(victorios::libc::searchHashFind(t, "beta"), reinterpret_cast<void*>(22));
    EXPECT_EQ(t.count, 3U);

    // A find-style lookup (updateData false) keeps the stored payload.
    EXPECT_GE(victorios::libc::searchHashInsert(t, "beta", nullptr, found, false), 0);
    EXPECT_TRUE(found);
    EXPECT_EQ(victorios::libc::searchHashFind(t, "beta"), reinterpret_cast<void*>(22));

    // Delete keeps the probe chain intact.
    EXPECT_TRUE(victorios::libc::searchHashDelete(t, "beta"));
    EXPECT_EQ(victorios::libc::searchHashFind(t, "beta"), nullptr);
    EXPECT_EQ(victorios::libc::searchHashFind(t, "alpha"), reinterpret_cast<void*>(1));
    EXPECT_EQ(victorios::libc::searchHashFind(t, "gamma"), reinterpret_cast<void*>(3));
    EXPECT_EQ(t.count, 2U);
    EXPECT_FALSE(victorios::libc::searchHashDelete(t, "beta"));
}

TEST(SearchOpsTest, TreeInsertFindWalkAndDelete)
{
    SearchTree t { };
    t.cmp = &strCmp;
    const char* keys[] = { "delta", "bravo", "alpha", "charlie", "echo" };
    for (size_t i = 0U; i < 5U; ++i)
        EXPECT_GE(victorios::libc::treeInsert(t, keys[i], reinterpret_cast<void*>(i + 1)), 0);

    EXPECT_GE(victorios::libc::treeFind(t, "charlie"), 0);
    EXPECT_EQ(victorios::libc::treeFind(t, "missing"), -1);

    // In-order walk visits keys sorted.
    std::string order;
    static std::string* s_out = &order;
    victorios::libc::treeWalk(t, [](const void* key, TwalkAction action, int depth) {
        (void)action;
        (void)depth;
        *s_out += static_cast<const char*>(key);
        *s_out += ';';
    });
    EXPECT_EQ(order, "alpha;bravo;charlie;delta;echo;");

    EXPECT_GE(victorios::libc::treeInsert(t, "bravo", reinterpret_cast<void*>(99)), 0);
    const int32_t b = victorios::libc::treeFind(t, "bravo");
    ASSERT_GE(b, 0);
    EXPECT_EQ(t.data[static_cast<size_t>(b)], reinterpret_cast<void*>(99));
}

TEST(SearchOpsTest, LinearSearchFindsOrAppends)
{
    int arr[4] = { 10, 20, 30, 0 };
    size_t n = 3U;
    const int key20 = 20;
    const int key40 = 40;
    EXPECT_EQ(victorios::libc::lsearchIdx(arr, n, sizeof(int), &key20,
                  [](const void* a, const void* b) {
                      return *static_cast<const int*>(a) - *static_cast<const int*>(b);
                  }),
        1LL);
    EXPECT_EQ(victorios::libc::lsearchIdx(arr, n, sizeof(int), &key40,
                  [](const void* a, const void* b) {
                      return *static_cast<const int*>(a) - *static_cast<const int*>(b);
                  }),
        -1LL);
}
