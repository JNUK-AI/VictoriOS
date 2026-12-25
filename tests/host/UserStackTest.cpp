#include "victorios/elf/UserStack.hpp"

#include <array>
#include <cstring>
#include <gtest/gtest.h>

using namespace victorios::elf;
using victorios::types::StringView;

TEST(UserStackTest, BuildsAlignedSystemVStackWithArgsEnvAndAuxv)
{
    std::array<uint8_t, 4096U> stack { };
    const uint64_t stackTop  = victorios::mm::kUserStackTop;
    const uint64_t stackBase = stackTop - stack.size();

    const StringView argv[] = { "/bin/xcu", "sh", "/etc/init.sh" };
    const StringView envp[] = { "PATH=/bin", "HOME=/" };
    const AuxEntry auxv[]   = {
        { kAtPagesz, 4096ULL },
        { kAtEntry, 0x401000ULL },
        { kAtPhdr, 0x400040ULL },
        { kAtPhent, 56ULL },
        { kAtPhnum, 4ULL },
    };

    uint64_t initialRsp = 0ULL;
    ASSERT_TRUE(UserStackBuilder::build(
        UserStackRequest {
            .stackBuf     = stack,
            .stackTopVirt = stackTop,
            .argv         = argv,
            .envp         = envp,
            .auxv         = auxv,
        },
        initialRsp));
    EXPECT_EQ(initialRsp % 16ULL, 0ULL);
    ASSERT_GE(initialRsp, stackBase);
    ASSERT_LT(initialRsp, stackTop);

    auto readQword = [&](size_t index) -> uint64_t {
        const size_t offset = static_cast<size_t>((initialRsp - stackBase) + index * 8ULL);
        uint64_t val        = 0ULL;
        std::memcpy(&val, stack.data() + offset, sizeof(val));
        return val;
    };
    auto readStr = [&](uint64_t virt) -> std::string {
        const size_t offset = static_cast<size_t>(virt - stackBase);
        return std::string(reinterpret_cast<const char*>(stack.data() + offset));
    };

    EXPECT_EQ(readQword(0U), 3ULL);
    EXPECT_EQ(readStr(readQword(1U)), "/bin/xcu");
    EXPECT_EQ(readStr(readQword(2U)), "sh");
    EXPECT_EQ(readStr(readQword(3U)), "/etc/init.sh");
    EXPECT_EQ(readQword(4U), 0ULL);
    EXPECT_EQ(readStr(readQword(5U)), "PATH=/bin");
    EXPECT_EQ(readStr(readQword(6U)), "HOME=/");
    EXPECT_EQ(readQword(7U), 0ULL);

    EXPECT_EQ(readQword(8U), kAtPagesz);
    EXPECT_EQ(readQword(9U), 4096ULL);
    EXPECT_EQ(readQword(10U), kAtEntry);
    EXPECT_EQ(readQword(11U), 0x401000ULL);
    EXPECT_EQ(readQword(18U), kAtRandom);
    EXPECT_GE(readQword(19U), stackBase);
    EXPECT_EQ(readQword(20U), kAtNull);
    EXPECT_EQ(readQword(21U), 0ULL);
}

TEST(UserStackTest, RejectsInvalidBuffersOverflowAndTooManyArguments)
{
    std::array<uint8_t, 64U> tinyStack { };
    const StringView argv[] = { "a_very_long_argument_that_exceeds_64_bytes_easily_with_pointers" };
    uint64_t rsp            = 0ULL;

    EXPECT_FALSE(UserStackBuilder::build(
        UserStackRequest { .stackBuf = tinyStack, .stackTopVirt = victorios::mm::kUserStackTop, .argv = argv }, rsp));
    EXPECT_FALSE(UserStackBuilder::build(
        UserStackRequest { .stackBuf = { }, .stackTopVirt = victorios::mm::kUserStackTop }, rsp));
    EXPECT_FALSE(UserStackBuilder::build(
        UserStackRequest { .stackBuf = tinyStack, .stackTopVirt = victorios::mm::kUserCanonicalLimit + 16ULL }, rsp));
    EXPECT_FALSE(UserStackBuilder::build(
        UserStackRequest { .stackBuf = tinyStack, .stackTopVirt = victorios::mm::kUserStackTop + 8ULL }, rsp));
    EXPECT_FALSE(UserStackBuilder::build(UserStackRequest { .stackBuf = tinyStack, .stackTopVirt = 32ULL }, rsp));

    std::array<StringView, 65U> manyArgs { };
    for (auto& a : manyArgs)
        a = "x";
    std::array<uint8_t, 4096U> okStack { };
    EXPECT_FALSE(UserStackBuilder::build(
        UserStackRequest { .stackBuf = okStack, .stackTopVirt = victorios::mm::kUserStackTop, .argv = manyArgs }, rsp));
}

TEST(UserStackTest, CopiesCallerRandomBytesIntoAtRandom)
{
    std::array<uint8_t, 4096U> stack { };
    const uint64_t stackTop  = victorios::mm::kUserStackTop;
    const uint64_t stackBase = stackTop - stack.size();
    const std::array<uint8_t, 16U> entropy {
        0xDEU,
        0xADU,
        0xBEU,
        0xEFU,
        0x11U,
        0x22U,
        0x33U,
        0x44U,
        0x55U,
        0x66U,
        0x77U,
        0x88U,
        0x99U,
        0xAAU,
        0xBBU,
        0xCCU,
    };
    uint64_t initialRsp = 0ULL;
    ASSERT_TRUE(UserStackBuilder::build(
        UserStackRequest { .stackBuf = stack, .stackTopVirt = stackTop, .randomBytes = entropy }, initialRsp));

    const size_t auxOff = static_cast<size_t>((initialRsp - stackBase) + 3ULL * 8ULL);
    uint64_t tag        = 0ULL;
    uint64_t addr       = 0ULL;
    std::memcpy(&tag, stack.data() + auxOff, sizeof(tag));
    std::memcpy(&addr, stack.data() + auxOff + 8ULL, sizeof(addr));
    ASSERT_EQ(tag, kAtRandom);
    ASSERT_GE(addr, stackBase);
    ASSERT_LE(addr + 16ULL, stackTop);
    EXPECT_EQ(std::memcmp(stack.data() + (addr - stackBase), entropy.data(), 16U), 0);
}
