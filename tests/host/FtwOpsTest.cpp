#include "victorios/libc/FtwOps.hpp"

#include <cstring>
#include <gtest/gtest.h>
#include <map>
#include <string>
#include <vector>

using victorios::libc::FtwFsHooks;
using victorios::libc::FtwInfo;
using victorios::libc::kFtwD;
using victorios::libc::kFtwDp;
using victorios::libc::kFtwF;
using victorios::libc::kFtwPhys;
using victorios::libc::kFtwSl;

namespace {

/// @brief Fake in-memory tree for walk tests.
struct FakeTree {
    /// @brief Map from path to type flags.
    std::map<std::string, uint32_t> types;
};

struct WalkRec {
    std::vector<std::pair<std::string, uint32_t>> seen;
};

/// @brief Shared walk context passed as the hooks ctx.
struct Bridge {
    FakeTree* tree;
    WalkRec* rec;
};

int64_t fakeStat(void* ctx, const char* path, uint32_t& typeFlags)
{
    auto* t = static_cast<Bridge*>(ctx)->tree;
    auto it = t->types.find(path);
    if (it == t->types.end()) {
        typeFlags = victorios::libc::kFtwNs;
        return -1LL;
    }
    typeFlags = it->second;
    return 0LL;
}

int64_t fakeList(void* ctx, const char* dirPath, char (*names)[64], size_t cap)
{
    auto* t = static_cast<Bridge*>(ctx)->tree;
    const std::string prefix = std::string(dirPath) + "/";
    size_t count = 0U;
    for (const auto& kv : t->types) {
        if (kv.first.compare(0, prefix.size(), prefix) != 0)
            continue;
        const std::string rest = kv.first.substr(prefix.size());
        if (rest.find('/') != std::string::npos)
            continue;
        if (count >= cap)
            break;
        std::strncpy(names[count], rest.c_str(), 63U);
        names[count][63] = '\0';
        ++count;
    }
    return static_cast<int64_t>(count);
}

int walkRec(const char* path, uint32_t typeFlags, const FtwInfo& info, void* ctx)
{
    auto* w = static_cast<Bridge*>(ctx)->rec;
    w->seen.emplace_back(path, typeFlags);
    (void)info;
    return 0;
}

} // namespace

TEST(FtwOpsTest, WalksTreePreOrderAndReportsTypes)
{
    FakeTree tree;
    tree.types["/root"] = kFtwD;
    tree.types["/root/a"] = kFtwF;
    tree.types["/root/b"] = kFtwD;
    tree.types["/root/b/c"] = kFtwF;
    tree.types["/root/link"] = kFtwSl;

    FtwFsHooks hooks { };
    hooks.statFn = &fakeStat;
    hooks.listFn = &fakeList;
    WalkRec rec;
    Bridge bridge { &tree, &rec };
    hooks.ctx = &bridge;
    char root[] = "/root";
    EXPECT_EQ(victorios::libc::ftwWalkRec(hooks, root, sizeof(root), &walkRec, 0, 0U, 32), 0);
    // Pre-order: dir first, then children.
    ASSERT_EQ(rec.seen.size(), 5U);
    EXPECT_EQ(rec.seen[0].first, "/root");
    EXPECT_EQ(rec.seen[0].second & kFtwD, kFtwD);
    bool sawC = false;
    for (const auto& e : rec.seen) {
        if (e.first == "/root/b/c")
            sawC = true;
    }
    EXPECT_TRUE(sawC);
}

TEST(FtwOpsTest, DepthFirstMarksDirectoriesPostOrder)
{
    FakeTree tree;
    tree.types["/d"] = kFtwD;
    tree.types["/d/x"] = kFtwF;

    FtwFsHooks hooks { };
    hooks.statFn = &fakeStat;
    hooks.listFn = &fakeList;
    WalkRec rec;
    Bridge bridge { &tree, &rec };
    hooks.ctx = &bridge;
    char root[] = "/d";
    EXPECT_EQ(victorios::libc::ftwWalkRec(hooks, root, sizeof(root), &walkRec, 0,
                  victorios::libc::kFtwDepth, 32),
        0);
    ASSERT_EQ(rec.seen.size(), 2U);
    EXPECT_EQ(rec.seen[0].first, "/d/x"); // child first in depth mode
    EXPECT_EQ(rec.seen[1].first, "/d");
    EXPECT_EQ(rec.seen[1].second & kFtwDp, kFtwDp);
}

TEST(FtwOpsTest, PhysFlagDoesNotDescendIntoSymlinkedDirsAndJoinWorks)
{
    FakeTree tree;
    tree.types["/top"] = kFtwD;
    tree.types["/top/ln"] = kFtwSl;

    FtwFsHooks hooks { };
    hooks.statFn = &fakeStat;
    hooks.listFn = &fakeList;
    WalkRec rec;
    Bridge bridge { &tree, &rec };
    hooks.ctx = &bridge;
    char root[] = "/top";
    EXPECT_EQ(victorios::libc::ftwWalkRec(hooks, root, sizeof(root), &walkRec, 0, kFtwPhys, 32), 0);
    ASSERT_EQ(rec.seen.size(), 2U);
    EXPECT_EQ(rec.seen[1].second & kFtwSl, kFtwSl);

    char joined[64] { };
    EXPECT_TRUE(victorios::libc::ftwJoinPath("/a/b", "c", joined, sizeof(joined)));
    EXPECT_STREQ(joined, "/a/b/c");
    EXPECT_TRUE(victorios::libc::ftwJoinPath("/", "c", joined, sizeof(joined)));
    EXPECT_STREQ(joined, "/c");
    EXPECT_EQ(victorios::libc::ftwBaseOffset("/a/b/c"), 5U);
}
