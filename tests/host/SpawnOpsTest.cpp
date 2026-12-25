#include "victorios/libc/SpawnOps.hpp"
#include "victorios/libc/WordexpOps.hpp"

#include <cstring>
#include <gtest/gtest.h>

using victorios::libc::SpawnAttr;
using victorios::libc::SpawnFdSink;
using victorios::libc::SpawnFileAction;
using victorios::libc::SpawnFileActions;
using victorios::libc::WordexpResult;

TEST(SpawnOpsTest, QueuesAndAppliesFileActionsInOrder)
{
    SpawnFileActions fa { };
    EXPECT_EQ(victorios::libc::spawnAddOpen(fa, 3, "/tmp/x", 0x41, 0644U), 0);
    EXPECT_EQ(victorios::libc::spawnAddDup2(fa, 1, 0), 0);
    EXPECT_EQ(victorios::libc::spawnAddClose(fa, 5), 0);
    EXPECT_EQ(fa.count, 3U);
    EXPECT_EQ(fa.items[0].kind, 0U);
    EXPECT_EQ(fa.items[0].fd, 3);
    EXPECT_STREQ(fa.items[0].path, "/tmp/x");
    EXPECT_EQ(fa.items[1].kind, 1U);
    EXPECT_EQ(fa.items[1].srcFd, 0);
    EXPECT_EQ(fa.items[2].kind, 2U);

    // Sink recording the applied operations.
    struct Log {
        std::string ops;
    };
    Log log;
    SpawnFdSink sink { };
    sink.ctx    = &log;
    sink.openFn = [](void* ctx, int fd, const char* path, int oflag, uint32_t) {
        auto* l = static_cast<Log*>(ctx);
        l->ops += "open" + std::to_string(fd) + path + std::to_string(oflag) + ";";
        return 0;
    };
    sink.dup2Fn = [](void* ctx, int fd, int srcFd) {
        auto* l = static_cast<Log*>(ctx);
        l->ops += "dup2" + std::to_string(fd) + "<" + std::to_string(srcFd) + ";";
        return 0;
    };
    sink.closeFn = [](void* ctx, int fd) {
        auto* l = static_cast<Log*>(ctx);
        l->ops += "close" + std::to_string(fd) + ";";
        return 0;
    };
    EXPECT_EQ(victorios::libc::spawnApplyActions(fa, sink), 0);
    EXPECT_EQ(log.ops, "open3/tmp/x65;dup21<0;close5;");

    // A failing action stops the sequence with its errno.
    SpawnFdSink bad { };
    bad.ctx    = nullptr;
    bad.openFn = [](void*, int, const char*, int, uint32_t) { return -13; };
    EXPECT_EQ(victorios::libc::spawnApplyActions(fa, bad), -13);

    // Full list rejects extra actions.
    SpawnFileActions full { };
    for (size_t i = 0U; i < victorios::libc::kMaxSpawnActions; ++i)
        EXPECT_EQ(victorios::libc::spawnAddClose(full, static_cast<int>(i)), 0);
    EXPECT_EQ(victorios::libc::spawnAddClose(full, 99), -1);
}

TEST(SpawnOpsTest, ChdirAndFchdirActionsValidateBounds)
{
    SpawnFileActions fa { };
    EXPECT_EQ(victorios::libc::spawnAddChdir(fa, nullptr), -1);
    EXPECT_EQ(victorios::libc::spawnAddChdir(fa, ""), -1);
    std::string tooLong(130U, 'a');
    EXPECT_EQ(victorios::libc::spawnAddChdir(fa, tooLong.c_str()), -1);
    EXPECT_EQ(fa.count, 0U);

    EXPECT_EQ(victorios::libc::spawnAddChdir(fa, "/tmp"), 0);
    EXPECT_EQ(fa.count, 1U);
    EXPECT_EQ(fa.items[0].kind, 3U);
    EXPECT_STREQ(fa.items[0].path, "/tmp");

    EXPECT_EQ(victorios::libc::spawnAddFchdir(fa, -1), -1);
    EXPECT_EQ(victorios::libc::spawnAddFchdir(fa, 5), 0);
    EXPECT_EQ(fa.count, 2U);
    EXPECT_EQ(fa.items[1].kind, 4U);
    EXPECT_EQ(fa.items[1].fd, 5);
}

TEST(SpawnOpsTest, AttributeSignalMaskHelpers)
{
    SpawnAttr attr { };
    EXPECT_FALSE(victorios::libc::spawnAttrHasSig(attr, 9));
    victorios::libc::spawnAttrSetSig(attr, 9);
    EXPECT_TRUE(victorios::libc::spawnAttrHasSig(attr, 9));
    EXPECT_FALSE(victorios::libc::spawnAttrHasSig(attr, 10));
    victorios::libc::spawnAttrSetSig(attr, 64);
    EXPECT_TRUE(victorios::libc::spawnAttrHasSig(attr, 64));
    EXPECT_FALSE(victorios::libc::spawnAttrHasSig(attr, 0));
    EXPECT_FALSE(victorios::libc::spawnAttrHasSig(attr, 65));
}

TEST(WordexpOpsTest, SplitsWordsAndExpandsVariables)
{
    WordexpResult res { };
    EXPECT_EQ(victorios::libc::wordexpSplitWords("  one  two\tthree ", res), 0);
    ASSERT_EQ(res.count, 3U);
    EXPECT_STREQ(res.words[0], "one");
    EXPECT_STREQ(res.words[1], "two");
    EXPECT_STREQ(res.words[2], "three");

    // Variable expansion appends the environment value.
    WordexpResult out { };
    bool cmd = false;
    EXPECT_EQ(victorios::libc::wordexpExpandVars("pre$HOME", out, cmd), 0);
    EXPECT_FALSE(cmd);
    ASSERT_GE(out.count, 1U);
    const char* home   = getenv("HOME");
    std::string expect = std::string("pre") + (home != nullptr ? home : "");
    EXPECT_STREQ(out.words[out.count - 1U], expect.c_str());

    // Brace form and unknown variables expand to empty.
    WordexpResult out2 { };
    EXPECT_EQ(victorios::libc::wordexpExpandVars("x${DEFINITELY_UNSET_VAR_12345}y", out2, cmd), 0);
    ASSERT_GE(out2.count, 1U);
    EXPECT_STREQ(out2.words[out2.count - 1U], "xy");

    // Command substitution is reported for WRDE_NOCMD handling.
    WordexpResult out3 { };
    EXPECT_EQ(victorios::libc::wordexpExpandVars("a`ls`b", out3, cmd), 0);
    EXPECT_TRUE(cmd);

    // Unbalanced brace is a syntax error.
    WordexpResult out4 { };
    EXPECT_EQ(victorios::libc::wordexpExpandVars("a${BAD", out4, cmd), victorios::libc::kWrdeSyntax);
    EXPECT_EQ(victorios::libc::kWrdeCmdSubst, 4);
    EXPECT_EQ(victorios::libc::kWrdeSyntax, 5);
}
