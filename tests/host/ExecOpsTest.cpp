#include "victorios/elf/ExecOps.hpp"

#include <cstring>
#include <gtest/gtest.h>
#include <vector>

using namespace victorios::elf;

namespace {

void appendTarEntry(
    std::vector<uint8_t>& tar, const char* name, char typeFlag, const char* linkName, const std::vector<uint8_t>& body)
{
    uint8_t hdr[512] { };
    std::memcpy(hdr, name, std::strlen(name));
    hdr[156] = static_cast<uint8_t>(typeFlag);
    if (linkName != nullptr) {
        std::memcpy(hdr + 157, linkName, std::strlen(linkName));
    }
    std::memcpy(hdr + 257, "ustar", 5U);
    hdr[263] = '0';
    hdr[264] = '0';

    size_t sz = body.size();
    for (int i = 10; i >= 0; --i) {
        hdr[124 + i] = static_cast<uint8_t>('0' + (sz & 7U));
        sz >>= 3U;
    }
    std::memset(hdr + 148, ' ', 8U);
    unsigned sum = 0U;
    for (size_t i = 0U; i < 512U; ++i) {
        sum += hdr[i];
    }
    for (int i = 5; i >= 0; --i) {
        hdr[148 + i] = static_cast<uint8_t>('0' + (sum & 7U));
        sum >>= 3U;
    }
    hdr[154] = '\0';
    hdr[155] = ' ';

    tar.insert(tar.end(), hdr, hdr + 512);
    if (!body.empty()) {
        tar.insert(tar.end(), body.begin(), body.end());
        const size_t pad = (512U - (body.size() % 512U)) % 512U;
        tar.insert(tar.end(), pad, 0U);
    }
}

} // namespace

TEST(ExecOpsTest, ResolvesTarElfImagesAndRejectsTruncationAndLoops)
{
    std::vector<uint8_t> elfBytes(64U, 0U);
    elfBytes[0] = 0x7FU;
    elfBytes[1] = 'E';
    elfBytes[2] = 'L';
    elfBytes[3] = 'F';
    std::vector<uint8_t> textBytes(64U, 'A');

    std::vector<uint8_t> tar;
    appendTarEntry(tar, "bin", '5', nullptr, { });
    appendTarEntry(tar, "bin/xcu", '0', nullptr, elfBytes);
    appendTarEntry(tar, "bin/notelf", '0', nullptr, textBytes);
    appendTarEntry(tar, "bin/sh", '2', "xcu", { });
    appendTarEntry(tar, "bin/abs_sh", '2', "/bin/xcu", { });
    appendTarEntry(tar, "bin/loop_a", '2', "loop_b", { });
    appendTarEntry(tar, "bin/loop_b", '2', "loop_a", { });
    appendTarEntry(tar, "bin/empty_link", '2', "", { });
    tar.insert(tar.end(), 1024U, 0U);

    const victorios::types::Span<const uint8_t> tarSpan(tar.data(), tar.size());
    victorios::types::Span<const uint8_t> outSpan { };

    EXPECT_FALSE(resolveTarElfImage({ }, "/bin/xcu", outSpan));
    EXPECT_FALSE(resolveTarElfImage(tarSpan, "", outSpan));
    EXPECT_FALSE(resolveTarElfImage(tarSpan, "/bin", outSpan));
    EXPECT_FALSE(resolveTarElfImage(tarSpan, "/bin/notelf", outSpan));
    EXPECT_FALSE(resolveTarElfImage(tarSpan, "/bin/missing", outSpan));
    EXPECT_FALSE(resolveTarElfImage(tarSpan, "/bin/loop_a", outSpan));
    EXPECT_FALSE(resolveTarElfImage(tarSpan, "/bin/empty_link", outSpan));

    EXPECT_TRUE(resolveTarElfImage(tarSpan, "/bin/xcu", outSpan));
    EXPECT_EQ(outSpan.size(), 64U);
    EXPECT_TRUE(resolveTarElfImage(tarSpan, "///bin/sh", outSpan));
    EXPECT_EQ(outSpan.size(), 64U);
    EXPECT_TRUE(resolveTarElfImage(tarSpan, "/bin/abs_sh", outSpan));
    EXPECT_EQ(outSpan.size(), 64U);

    std::string overlong(300U, 'a');
    EXPECT_FALSE(resolveTarElfImage(tarSpan, victorios::types::StringView(overlong.data(), overlong.size()), outSpan));

    char buf[8] { };
    size_t len = 0U;
    EXPECT_FALSE(appendBoundedPathStrict(nullptr, len, 8U, "a"));
    EXPECT_FALSE(appendBoundedPathStrict(buf, len, 0U, "a"));
    EXPECT_TRUE(appendBoundedPathStrict(buf, len, 8U, "abc"));
    EXPECT_FALSE(appendBoundedPathStrict(buf, len, 8U, "12345"));
    EXPECT_EQ(len, 3U);

    char symPath[kExecPathCapacity] { };
    size_t symLen = 0U;
    EXPECT_FALSE(resolveExecSymlinkStep("", symPath, symLen));
    EXPECT_FALSE(resolveExecSymlinkStep("///", symPath, symLen));
    EXPECT_FALSE(
        resolveExecSymlinkStep(victorios::types::StringView(overlong.data(), overlong.size()), symPath, symLen));
    std::string absOverlong = "/" + overlong;
    EXPECT_FALSE(
        resolveExecSymlinkStep(victorios::types::StringView(absOverlong.data(), absOverlong.size()), symPath, symLen));
}

TEST(ExecOpsTest, SecureExecDigestAuxvAndFrameScrubbing)
{
    victorios::sched::ThreadControlBlock thr { };
    victorios::sys::Sha256Digest actual { };
    actual.bytes[0]  = 0x11U;
    actual.bytes[31] = 0x22U;
    EXPECT_FALSE(consumeSecureExecState(thr, true, actual));
    EXPECT_FALSE(thr.execVerified);

    armSecureExecState(thr, true, nullptr);
    EXPECT_FALSE(thr.pendingSecureExec);

    armSecureExecState(thr, true, actual.bytes);
    EXPECT_TRUE(thr.pendingSecureExec);
    EXPECT_EQ(thr.expectedExecDigest[0], 0x11U);
    EXPECT_TRUE(consumeSecureExecState(thr, true, actual));
    EXPECT_FALSE(thr.pendingSecureExec);
    EXPECT_TRUE(thr.execVerified);
    EXPECT_EQ(thr.expectedExecDigest[0], 0U);
    EXPECT_EQ(thr.expectedExecDigest[31], 0U);

    armSecureExecState(thr, true, actual.bytes);
    victorios::sys::Sha256Digest wrong = actual;
    wrong.bytes[0]                     = 0x99U;
    EXPECT_FALSE(consumeSecureExecState(thr, true, wrong));
    EXPECT_FALSE(thr.execVerified);
    EXPECT_EQ(thr.expectedExecDigest[0], 0U);

    armSecureExecState(thr, false, actual.bytes);
    EXPECT_FALSE(thr.pendingSecureExec);

    victorios::mm::ElfLoadInfo info { };
    info.phdrVaddr    = 0x400040ULL;
    info.phentSize    = 56U;
    info.phnum        = 5U;
    info.entryAddress = 0x401234ULL;
    AuxEntry auxv[kMaxExecAuxEntries] { };
    EXPECT_EQ(buildExecAuxVector(info, 0ULL, false, auxv), 6U);
    EXPECT_EQ(auxv[5].type, kAtSecure);
    EXPECT_EQ(auxv[5].value, 0ULL);
    EXPECT_EQ(buildExecAuxVector(info, 0x20000000ULL, true, auxv), 7U);
    EXPECT_EQ(auxv[5].value, 1ULL);
    EXPECT_EQ(auxv[6].type, kAtBase);
    EXPECT_EQ(auxv[6].value, 0x20000000ULL);

    victorios::abi::SyscallFrame frame { };
    frame.rbx  = 1ULL;
    frame.rbp  = 2ULL;
    frame.r12  = 3ULL;
    frame.r13  = 4ULL;
    frame.r14  = 5ULL;
    frame.r15  = 6ULL;
    frame.arg2 = 7ULL;
    resetExecReturnFrame(frame, 0x401000ULL, 0x7FFFFFFFE000ULL);
    EXPECT_EQ(frame.userRip, 0x401000ULL);
    EXPECT_EQ(frame.userRsp, 0x7FFFFFFFE000ULL);
    EXPECT_EQ(frame.userRflags, victorios::abi::kUserRflagsForced);
    EXPECT_EQ(frame.rbx, 0ULL);
    EXPECT_EQ(frame.rbp, 0ULL);
    EXPECT_EQ(frame.r12, 0ULL);
    EXPECT_EQ(frame.r13, 0ULL);
    EXPECT_EQ(frame.r14, 0ULL);
    EXPECT_EQ(frame.r15, 0ULL);
    EXPECT_EQ(frame.arg2, 0ULL);
}

TEST(ExecOpsTest, LoadCursorPcidAffinityAndProcSpawnBounds)
{
    EXPECT_EQ(computeExecLoadCursor(victorios::mm::kUserMmapBase, 8192ULL, 0ULL),
        victorios::mm::kUserMmapBase + 8192ULL + 4096ULL);
    EXPECT_EQ(computeExecLoadCursor(victorios::mm::kUserMmapLimit, 4096ULL, 0ULL), victorios::mm::kUserMmapLimit);
    EXPECT_EQ(
        computeExecLoadCursor(victorios::mm::kUserMmapLimit - 4096ULL, 8192ULL, 0ULL), victorios::mm::kUserMmapLimit);
    EXPECT_EQ(
        computeExecLoadCursor(victorios::mm::kUserMmapLimit - 4096ULL, 4096ULL, 5ULL), victorios::mm::kUserMmapLimit);

    EXPECT_EQ(computeForkChildPcid(0U), 7U);
    EXPECT_EQ(computeForkChildPcid(127U), 134U);
    EXPECT_EQ(computeForkChildPcid(128U), 7U);

    EXPECT_EQ(selectUserThreadAffinityCpu(false, 4U, 2U, 1U, 3U), 0U);
    EXPECT_EQ(selectUserThreadAffinityCpu(true, 1U, 2U, 0U, 3U), 0U);
    EXPECT_EQ(selectUserThreadAffinityCpu(true, 4U, 0U, 0U, 3U), 0U);
    EXPECT_EQ(selectUserThreadAffinityCpu(true, 4U, 1U, 0U, 0U), 1U);
    EXPECT_EQ(selectUserThreadAffinityCpu(true, 4U, 1U, 0U, 1U), 2U);
    EXPECT_EQ(selectUserThreadAffinityCpu(true, 4U, 1U, 0U, 2U), 3U);

    EXPECT_TRUE(validateProcSpawnArgs(true, 0x401000ULL, 0x7FFFF000ULL, 0ULL));
    EXPECT_FALSE(validateProcSpawnArgs(false, 0x401000ULL, 0x7FFFF000ULL, 0ULL));
    EXPECT_FALSE(validateProcSpawnArgs(true, 0ULL, 0x7FFFF000ULL, 0ULL));
    EXPECT_FALSE(validateProcSpawnArgs(true, 0x401000ULL, victorios::mm::kUserCanonicalLimit, 0ULL));
    EXPECT_FALSE(validateProcSpawnArgs(true, 0x401000ULL, 0x7FFFF000ULL, victorios::mm::kUserCanonicalLimit));
}
