#include "victorios/abi/Syscall.hpp"
#include "victorios/elf/Elf64.hpp"
#include "victorios/elf/ExecOps.hpp"
#include "victorios/elf/PhdrWalkOps.hpp"
#include "victorios/libc/MadviseOps.hpp"
#include "victorios/libc/Runtime.hpp"
#include "victorios/libc/ThreadAtExit.hpp"

#include <gtest/gtest.h>
#include <stddef.h>
#include <stdint.h>

namespace {

struct DtorTrace {
    int order[16] {};
    size_t count { 0U };
};

struct DtorNode {
    DtorTrace* trace { nullptr };
    int id { 0 };
    victorios::libc::ThreadAtExitRegistryImpl<8U>* reentrantReg { nullptr };
    int reentrantId { 0 };
};

void recordDtor(void* raw) noexcept
{
    DtorNode* node = static_cast<DtorNode*>(raw);
    if ((node != nullptr) && (node->trace != nullptr) && (node->trace->count < 16U)) {
        node->trace->order[node->trace->count++] = node->id;
    }
    if ((node != nullptr) && (node->reentrantReg != nullptr)) {
        static DtorNode nested {};
        nested.trace = node->trace;
        nested.id    = node->reentrantId;
        (void)node->reentrantReg->registerDtor(&recordDtor, &nested, nullptr);
        node->reentrantReg = nullptr;
    }
}

void dummyPluginDtor(void* raw) noexcept
{
    int* counter = static_cast<int*>(raw);
    if (counter != nullptr) {
        ++(*counter);
    }
}

} // namespace

TEST(CxxAbiLandingTest, AbiResourceCeilingsAndStagingTiersMatchContract)
{
    EXPECT_EQ(victorios::abi::kMaxExecImageBytes, 268435456ULL);
    EXPECT_EQ(victorios::abi::kFallbackExecImageBytes, 4194304ULL);
    EXPECT_EQ(victorios::abi::kDefaultRlimitAs, 70368744177664ULL);
    EXPECT_EQ(victorios::abi::kMaxVmMapBytes, 70368744177664ULL);

    EXPECT_EQ(victorios::elf::selectExecStagingBytes(0ULL), 4194304ULL);
    EXPECT_EQ(victorios::elf::selectExecStagingBytes(134217727ULL), 4194304ULL);
    EXPECT_EQ(victorios::elf::selectExecStagingBytes(134217728ULL), 33554432ULL);
    EXPECT_EQ(victorios::elf::selectExecStagingBytes(268435456ULL), 67108864ULL);
    EXPECT_EQ(victorios::elf::selectExecStagingBytes(536870912ULL), 134217728ULL);
    EXPECT_EQ(victorios::elf::selectExecStagingBytes(1073741824ULL), 268435456ULL);
    EXPECT_EQ(victorios::elf::selectExecStagingBytes(UINT64_MAX), 268435456ULL);

    static_assert(offsetof(victorios::libc::ThreadControlBlock, self) == 0U);
    static_assert(offsetof(victorios::libc::ThreadControlBlock, stackGuard) == 0x28U);
    EXPECT_EQ(victorios::libc::kThreadAtExitCapacity, 64U);
}

TEST(CxxAbiLandingTest, ThreadAtExitExecutesLifoAndRejectsInvalidOrFull)
{
    victorios::libc::ThreadAtExitRegistryImpl<4U> reg;
    EXPECT_FALSE(reg.registerDtor(nullptr, nullptr, nullptr));
    EXPECT_EQ(reg.count(), 0U);

    DtorTrace trace;
    DtorNode n1 { &trace, 1, nullptr, 0 };
    DtorNode n2 { &trace, 2, nullptr, 0 };
    DtorNode n3 { &trace, 3, nullptr, 0 };
    DtorNode n4 { &trace, 4, nullptr, 0 };
    DtorNode n5 { &trace, 5, nullptr, 0 };

    EXPECT_TRUE(reg.registerDtor(&recordDtor, &n1, nullptr));
    EXPECT_TRUE(reg.registerDtor(&recordDtor, &n2, nullptr));
    EXPECT_TRUE(reg.registerDtor(&recordDtor, &n3, nullptr));
    EXPECT_TRUE(reg.registerDtor(&recordDtor, &n4, nullptr));
    EXPECT_FALSE(reg.registerDtor(&recordDtor, &n5, nullptr));
    EXPECT_EQ(reg.count(), 4U);

    reg.runAll();
    ASSERT_EQ(trace.count, 4U);
    EXPECT_EQ(trace.order[0], 4);
    EXPECT_EQ(trace.order[1], 3);
    EXPECT_EQ(trace.order[2], 2);
    EXPECT_EQ(trace.order[3], 1);
    EXPECT_EQ(reg.count(), 0U);

    EXPECT_TRUE(reg.registerDtor(&recordDtor, &n1, nullptr));
    reg.reset();
    EXPECT_EQ(reg.count(), 0U);
}

TEST(CxxAbiLandingTest, ThreadAtExitHandlesRangeFilteringAndReentrantRegistration)
{
    victorios::libc::ThreadAtExitRegistryImpl<8U> reg;
    DtorTrace trace;
    DtorNode keep { &trace, 10, nullptr, 0 };
    DtorNode dropA { &trace, 20, nullptr, 0 };
    DtorNode dropB { &trace, 30, &reg, 99 };
    int fnHit = 0;

    EXPECT_TRUE(reg.registerDtor(&recordDtor, &keep, __builtin_bit_cast(void*, uint64_t { 0x10000ULL })));
    EXPECT_TRUE(reg.registerDtor(&recordDtor, &dropA, __builtin_bit_cast(void*, uint64_t { 0x50100ULL })));
    EXPECT_TRUE(reg.registerDtor(&recordDtor, &dropB, __builtin_bit_cast(void*, uint64_t { 0x50200ULL })));
    const uint64_t fnAddr = __builtin_bit_cast(uint64_t, &dummyPluginDtor);
    EXPECT_TRUE(reg.registerDtor(&dummyPluginDtor, &fnHit, nullptr));

    EXPECT_EQ(reg.runMatchingRange(0x50000ULL, 0x50000ULL), 0U);
    EXPECT_EQ(reg.runMatchingRange(0x60000ULL, 0x50000ULL), 0U);
    EXPECT_EQ(reg.runMatchingRange(0x50000ULL, 0x51000ULL), 2U);
    ASSERT_EQ(trace.count, 2U);
    EXPECT_EQ(trace.order[0], 30);
    EXPECT_EQ(trace.order[1], 20);
    EXPECT_EQ(reg.count(), 3U);

    EXPECT_EQ(reg.runMatchingRange(fnAddr, fnAddr + 4ULL), 1U);
    EXPECT_EQ(fnHit, 1);

    reg.runAll();
    ASSERT_EQ(trace.count, 4U);
    EXPECT_EQ(trace.order[2], 99);
    EXPECT_EQ(trace.order[3], 10);
}

TEST(CxxAbiLandingTest, PhdrWalkValidatesBoundsComputesBiasAndMatchesSegments)
{
    victorios::elf::Elf64ProgramHeader phdrs[3] {};
    phdrs[0].type   = victorios::elf::kProgramTypePhdr;
    phdrs[0].vaddr  = 0x40ULL;
    phdrs[1].type   = victorios::elf::kProgramTypeLoad;
    phdrs[1].offset = 0ULL;
    phdrs[1].vaddr  = 0x0ULL;
    phdrs[1].filesz = 0x1000ULL;
    phdrs[1].memsz  = 0x2000ULL;
    phdrs[2].type   = victorios::elf::kProgramTypeGnuEhFrame;
    phdrs[2].memsz  = 0x40ULL;

    EXPECT_EQ(victorios::elf::kProgramTypeGnuEhFrame, 0x6474E550U);
    EXPECT_EQ(victorios::elf::kProgramTypeGnuStack, 0x6474E551U);
    EXPECT_EQ(victorios::elf::findEhFramePhdr(nullptr, 3U), nullptr);
    EXPECT_EQ(victorios::elf::findEhFramePhdr(phdrs, 0U), nullptr);
    EXPECT_EQ(victorios::elf::findEhFramePhdr(phdrs, 65U), nullptr);
    EXPECT_EQ(victorios::elf::findEhFramePhdr(phdrs, 2U), nullptr);
    EXPECT_EQ(victorios::elf::findEhFramePhdr(phdrs, 3U), &phdrs[2]);

    EXPECT_FALSE(victorios::elf::isValidPhdrTable(0ULL, sizeof(victorios::elf::Elf64ProgramHeader), 3U));
    EXPECT_FALSE(victorios::elf::isValidPhdrTable(
        victorios::abi::kUserCanonicalLimit, sizeof(victorios::elf::Elf64ProgramHeader), 3U));
    EXPECT_FALSE(victorios::elf::isValidPhdrTable(0x400040ULL, 16ULL, 3U));
    EXPECT_FALSE(victorios::elf::isValidPhdrTable(0x400040ULL, sizeof(victorios::elf::Elf64ProgramHeader), 0U));
    EXPECT_FALSE(victorios::elf::isValidPhdrTable(0x400040ULL, sizeof(victorios::elf::Elf64ProgramHeader), 65U));
    EXPECT_FALSE(victorios::elf::isValidPhdrTable(
        victorios::abi::kUserCanonicalLimit - 8ULL, sizeof(victorios::elf::Elf64ProgramHeader), 3U));
    EXPECT_TRUE(victorios::elf::isValidPhdrTable(0x400040ULL, sizeof(victorios::elf::Elf64ProgramHeader), 3U));

    uint64_t bias = 0ULL;
    EXPECT_FALSE(victorios::elf::computeStaticPieLoadBias(0x400040ULL, nullptr, 3U, bias));
    EXPECT_FALSE(victorios::elf::computeStaticPieLoadBias(0x400040ULL, phdrs, 0U, bias));
    EXPECT_TRUE(victorios::elf::computeStaticPieLoadBias(0x400040ULL, phdrs, 3U, bias));
    EXPECT_EQ(bias, 0x400000ULL);

    phdrs[0].vaddr = 0x500000ULL;
    EXPECT_FALSE(victorios::elf::computeStaticPieLoadBias(0x400040ULL, phdrs, 3U, bias));

    phdrs[0].type  = victorios::elf::kProgramTypeGnuStack;
    phdrs[1].vaddr = 0x1000ULL;
    EXPECT_TRUE(victorios::elf::computeStaticPieLoadBias(0x200040ULL, phdrs, 3U, bias));
    EXPECT_EQ(bias, 0x1FF000ULL);

    EXPECT_FALSE(victorios::elf::computeStaticPieLoadBias(0x0040ULL, phdrs, 3U, bias));
    phdrs[1].type = victorios::elf::kProgramTypeGnuStack;
    EXPECT_FALSE(victorios::elf::computeStaticPieLoadBias(0x200040ULL, phdrs, 3U, bias));

    phdrs[1].type  = victorios::elf::kProgramTypeLoad;
    phdrs[1].vaddr = 0x1000ULL;
    EXPECT_FALSE(victorios::elf::addressInLoadedSegments(0ULL, 0x400000ULL, phdrs, 3U));
    EXPECT_FALSE(victorios::elf::addressInLoadedSegments(0x401000ULL, 0x400000ULL, nullptr, 3U));
    EXPECT_FALSE(victorios::elf::addressInLoadedSegments(0x401000ULL, 0x400000ULL, phdrs, 0U));
    EXPECT_FALSE(victorios::elf::addressInLoadedSegments(0x401000ULL, 0x400000ULL, phdrs, 65U));
    EXPECT_TRUE(victorios::elf::addressInLoadedSegments(0x401000ULL, 0x400000ULL, phdrs, 3U));
    EXPECT_FALSE(victorios::elf::addressInLoadedSegments(0x403000ULL, 0x400000ULL, phdrs, 3U));

    phdrs[1].vaddr = UINT64_MAX - 10ULL;
    phdrs[1].memsz = 32ULL;
    EXPECT_FALSE(victorios::elf::addressInLoadedSegments(0x401000ULL, 0x400000ULL, phdrs, 3U));

    phdrs[1].vaddr = UINT64_MAX - 10ULL;
    phdrs[1].memsz = 8ULL;
    EXPECT_FALSE(victorios::elf::addressInLoadedSegments(0x401000ULL, 0x400000ULL, phdrs, 3U));

    phdrs[1].vaddr = 0x1000ULL;
    phdrs[1].memsz = 0x1000ULL;
    EXPECT_FALSE(victorios::elf::addressInLoadedSegments(0x401000ULL, UINT64_MAX - 0x500ULL, phdrs, 3U));
}

TEST(CxxAbiLandingTest, MadviseValidatorEnforcesAlignmentBoundsAndCodes)
{
    EXPECT_TRUE(victorios::libc::isValidMadviseAdvice(victorios::libc::kMadvNormal));
    EXPECT_TRUE(victorios::libc::isValidMadviseAdvice(victorios::libc::kMadvRandom));
    EXPECT_TRUE(victorios::libc::isValidMadviseAdvice(victorios::libc::kMadvSequential));
    EXPECT_TRUE(victorios::libc::isValidMadviseAdvice(victorios::libc::kMadvWillNeed));
    EXPECT_TRUE(victorios::libc::isValidMadviseAdvice(victorios::libc::kMadvDontNeed));
    EXPECT_FALSE(victorios::libc::isValidMadviseAdvice(-1));
    EXPECT_FALSE(victorios::libc::isValidMadviseAdvice(5));

    EXPECT_TRUE(victorios::libc::isValidMadviseRequest(0ULL, 0U, victorios::libc::kMadvNormal));
    EXPECT_FALSE(victorios::libc::isValidMadviseRequest(0ULL, 4096U, victorios::libc::kMadvNormal));
    EXPECT_FALSE(victorios::libc::isValidMadviseRequest(0x400001ULL, 4096U, victorios::libc::kMadvRandom));
    EXPECT_FALSE(victorios::libc::isValidMadviseRequest(0x400000ULL, 4096U, 99));
    EXPECT_FALSE(victorios::libc::isValidMadviseRequest(
        victorios::abi::kUserCanonicalLimit, 4096U, victorios::libc::kMadvNormal));
    EXPECT_FALSE(victorios::libc::isValidMadviseRequest(
        victorios::abi::kUserCanonicalLimit - 4096ULL, 8192U, victorios::libc::kMadvNormal));
    EXPECT_TRUE(victorios::libc::isValidMadviseRequest(
        victorios::abi::kUserCanonicalLimit - 4096ULL, 4096U, victorios::libc::kMadvDontNeed));
}
