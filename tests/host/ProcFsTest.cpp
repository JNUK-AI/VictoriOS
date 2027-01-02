#include "victorios/sys/ProcFs.hpp"

#include <gtest/gtest.h>
#include <string>

using namespace victorios::sys;

TEST(ProcFsTest, ParsesGlobalAndPerPidPathsCleanly)
{
    int32_t pid = 0;
    EXPECT_EQ(ProcFs::parsePath("/", pid), ProcPathKind::None);
    EXPECT_EQ(ProcFs::parsePath("/etc/passwd", pid), ProcPathKind::None);
    EXPECT_EQ(ProcFs::parsePath("/proc", pid), ProcPathKind::RootDir);
    EXPECT_EQ(ProcFs::parsePath("/proc/", pid), ProcPathKind::None);
    EXPECT_EQ(ProcFs::parsePath("/proc/stat", pid), ProcPathKind::Stat);
    EXPECT_EQ(ProcFs::parsePath("/proc/meminfo", pid), ProcPathKind::MemInfo);
    EXPECT_EQ(ProcFs::parsePath("/proc/loadavg", pid), ProcPathKind::LoadAvg);
    EXPECT_EQ(ProcFs::parsePath("/proc/uptime", pid), ProcPathKind::Uptime);
    EXPECT_EQ(ProcFs::parsePath("/proc/ras", pid), ProcPathKind::Ras);
    EXPECT_EQ(ProcFs::parsePath("/proc/abc", pid), ProcPathKind::None);
    EXPECT_EQ(ProcFs::parsePath("/proc/0", pid), ProcPathKind::None);
    EXPECT_EQ(ProcFs::parsePath("/proc/9999999", pid), ProcPathKind::None);

    EXPECT_EQ(ProcFs::parsePath("/proc/12", pid), ProcPathKind::PidDir);
    EXPECT_EQ(pid, 12);
    EXPECT_EQ(ProcFs::parsePath("/proc/12/stat", pid), ProcPathKind::PidStat);
    EXPECT_EQ(pid, 12);
    EXPECT_EQ(ProcFs::parsePath("/proc/12/status", pid), ProcPathKind::PidStatus);
    EXPECT_EQ(ProcFs::parsePath("/proc/12/cmdline", pid), ProcPathKind::PidCmdline);
    EXPECT_EQ(ProcFs::parsePath("/proc/12/cwd", pid), ProcPathKind::PidCwd);
    EXPECT_EQ(pid, 12);
    EXPECT_EQ(ProcFs::parsePath("/proc/12/unknown", pid), ProcPathKind::None);

    const int32_t h     = ProcFs::packHandle(ProcPathKind::PidStat, 12);
    ProcPathKind kind   = ProcPathKind::None;
    int32_t unpackedPid = 0;
    ProcFs::unpackHandle(h, kind, unpackedPid);
    EXPECT_EQ(kind, ProcPathKind::PidStat);
    EXPECT_EQ(unpackedPid, 12);

    // 24-bit PID packing prevents aliasing PID 65537 onto PID 1.
    const int32_t highH = ProcFs::packHandle(ProcPathKind::PidStatus, 70000);
    EXPECT_GE(highH, 0);
    ProcFs::unpackHandle(highH, kind, unpackedPid);
    EXPECT_EQ(kind, ProcPathKind::PidStatus);
    EXPECT_EQ(unpackedPid, 70000);

    const int32_t maxH = ProcFs::packHandle(ProcPathKind::PidFdEntry, ProcFs::kMaxPackedProcPid);
    EXPECT_GE(maxH, 0);
    ProcFs::unpackHandle(maxH, kind, unpackedPid);
    EXPECT_EQ(kind, ProcPathKind::PidFdEntry);
    EXPECT_EQ(unpackedPid, ProcFs::kMaxPackedProcPid);
}

TEST(ProcFsTest, FormatsStatMemInfoLoadAvgUptimeAndPidFiles)
{
    ProcessTable procs;
    EXPECT_EQ(procs.createInitProcess(), 1);
    const int32_t child = procs.forkProcess(1);
    ASSERT_GT(child, 1);
    EXPECT_TRUE(procs.setComm(child, "/bin/top", 8U));
    EXPECT_STREQ(procs.findProcess(child)->comm, "top");
    EXPECT_FALSE(procs.setComm(999, "/bin/top", 8U));
    EXPECT_FALSE(procs.setComm(child, "/", 1U));

    char buf[512] {};
    const size_t statLen = ProcFs::renderStat(1000ULL, 120ULL, 30ULL, buf, sizeof(buf));
    EXPECT_GT(statLen, 10U);
    EXPECT_NE(std::string(buf).find("cpu  120 0 30 850"), std::string::npos);

    const size_t memLen = ProcFs::renderMemInfo(2U, buf, sizeof(buf));
    EXPECT_GT(memLen, 20U);
    EXPECT_NE(std::string(buf).find("MemTotal:"), std::string::npos);

    const size_t loadLen = ProcFs::renderLoadAvg(2U, child, buf, sizeof(buf));
    EXPECT_GT(loadLen, 10U);
    EXPECT_NE(std::string(buf).find("0.00 0.00 0.00 1/2 2"), std::string::npos);

    const size_t upLen = ProcFs::renderUptime(509ULL, buf, sizeof(buf));
    EXPECT_GT(upLen, 5U);
    EXPECT_STREQ(buf, "5.09 5.09\n");

    const ProcessEntry* childEntry = procs.findProcess(child);
    ASSERT_NE(childEntry, nullptr);
    const size_t pidStatLen = ProcFs::renderPidStat(*childEntry, 15ULL, 4ULL, buf, sizeof(buf));
    EXPECT_GT(pidStatLen, 20U);
    EXPECT_NE(std::string(buf).find("2 (top) R 1 2 2"), std::string::npos);

    const size_t statusLen = ProcFs::renderPidStatus(*childEntry, buf, sizeof(buf), 0x1234ULL);
    EXPECT_NE(std::string(buf, statusLen).find("Name:\ttop"), std::string::npos);
    EXPECT_NE(std::string(buf, statusLen).find("SigIgn:\t0000000000001234\n"), std::string::npos);

    ProcessEntry nonRoot = *childEntry;
    nonRoot.creds.uid    = 1000U;
    nonRoot.creds.euid   = 1001U;
    nonRoot.creds.suid   = 1002U;
    nonRoot.creds.gid    = 2000U;
    nonRoot.creds.egid   = 2001U;
    nonRoot.creds.sgid   = 2002U;
    const size_t nrLen   = ProcFs::renderPidStatus(nonRoot, buf, sizeof(buf), 0ULL);
    EXPECT_NE(std::string(buf, nrLen).find("Uid:\t1000\t1001\t1002\t1001\n"), std::string::npos);
    EXPECT_NE(std::string(buf, nrLen).find("Gid:\t2000\t2001\t2002\t2001\n"), std::string::npos);

    const size_t cmdLen = ProcFs::renderPidCmdline(*childEntry, buf, sizeof(buf));
    EXPECT_EQ(cmdLen, 4U);
    EXPECT_STREQ(buf, "top");

    char name[32] {};
    ProcFs::RootEntryOut rootOut { name, sizeof(name), false, 0ULL };
    EXPECT_EQ(ProcFs::listRootEntry(procs, 0U, rootOut), 4LL);
    EXPECT_STREQ(name, "stat");
    EXPECT_FALSE(rootOut.isDir);
    EXPECT_EQ(ProcFs::listRootEntry(procs, 4U, rootOut), 4LL);
    EXPECT_STREQ(name, "edac");
    EXPECT_FALSE(rootOut.isDir);
    EXPECT_EQ(ProcFs::listRootEntry(procs, 5U, rootOut), 10LL);
    EXPECT_STREQ(name, "redundancy");
    EXPECT_FALSE(rootOut.isDir);
    EXPECT_EQ(ProcFs::listRootEntry(procs, 6U, rootOut), 11LL);
    EXPECT_STREQ(name, "edac_badram");
    EXPECT_FALSE(rootOut.isDir);
    EXPECT_EQ(ProcFs::listRootEntry(procs, 7U, rootOut), 3LL);
    EXPECT_STREQ(name, "ras");
    EXPECT_FALSE(rootOut.isDir);
    EXPECT_EQ(ProcFs::listRootEntry(procs, 8U, rootOut), 8LL);
    EXPECT_STREQ(name, "services");
    EXPECT_FALSE(rootOut.isDir);
    EXPECT_EQ(ProcFs::listRootEntry(procs, 9U, rootOut), 1LL);
    EXPECT_STREQ(name, "1");
    EXPECT_TRUE(rootOut.isDir);
    EXPECT_EQ(ProcFs::listRootEntry(procs, 10U, rootOut), 1LL);
    EXPECT_STREQ(name, "2");
    EXPECT_EQ(ProcFs::listRootEntry(procs, 11U, rootOut), 0LL);

    int32_t badRamPid = 0;
    EXPECT_EQ(ProcFs::parsePath("/proc/edac_badram", badRamPid), ProcPathKind::EdacBadRam);
    int32_t rasPid = 0;
    EXPECT_EQ(ProcFs::parsePath("/proc/ras", rasPid), ProcPathKind::Ras);
    int32_t svcPid = 0;
    EXPECT_EQ(ProcFs::parsePath("/proc/services", svcPid), ProcPathKind::Services);

    victorios::ipc::PlatformRasSnapshot ras {};
    ras.ecamBus0          = 1U;
    ras.platformMsiMask   = 0x10U;
    ras.platformFailovers = 1ULL;
    const size_t rasLen   = ProcFs::formatRasInfo(ras, buf, sizeof(buf));
    EXPECT_GT(rasLen, 40U);
    EXPECT_NE(std::string(buf, rasLen).find("EcamBus0:           1"), std::string::npos);
    EXPECT_NE(std::string(buf, rasLen).find("PlatformMsiMask:    0x0000000000000010"), std::string::npos);
    EXPECT_NE(std::string(buf, rasLen).find("PlatformFailovers:  1"), std::string::npos);

    uint64_t inode = 0ULL;

    EXPECT_EQ(ProcFs::listPidEntry(child, 0U, name, sizeof(name), inode), 4LL);
    EXPECT_STREQ(name, "stat");
    EXPECT_EQ(ProcFs::listPidEntry(child, 3U, name, sizeof(name), inode), 3LL);
    EXPECT_STREQ(name, "cwd");
    EXPECT_EQ(ProcFs::listPidEntry(child, 4U, name, sizeof(name), inode), 2LL);
    EXPECT_STREQ(name, "fd");
    EXPECT_EQ(ProcFs::listPidEntry(child, 5U, name, sizeof(name), inode), 0LL);

    int32_t outPid = 0;
    int32_t outFd  = -1;
    EXPECT_EQ(ProcFs::parsePathWithCaller("/proc/self", 5, outPid, outFd), ProcPathKind::SelfLink);
    EXPECT_EQ(outPid, 5);
    EXPECT_EQ(ProcFs::parsePathWithCaller("/proc/self/status", 5, outPid, outFd), ProcPathKind::PidStatus);
    EXPECT_EQ(outPid, 5);
    EXPECT_EQ(ProcFs::parsePathWithCaller("/proc/self/fd", 5, outPid, outFd), ProcPathKind::PidFdDir);
    EXPECT_EQ(outPid, 5);
    EXPECT_EQ(ProcFs::parsePathWithCaller("/proc/self/fd/2", 5, outPid, outFd), ProcPathKind::PidFdEntry);
    EXPECT_EQ(outPid, 5);
    EXPECT_EQ(outFd, 2);
    EXPECT_EQ(ProcFs::parsePathWithCaller("/dev/fd", 5, outPid, outFd), ProcPathKind::PidFdDir);
    EXPECT_EQ(ProcFs::parsePathWithCaller("/dev/fd/64", 5, outPid, outFd), ProcPathKind::PidFdEntry);
    EXPECT_EQ(outFd, 64);
    EXPECT_EQ(ProcFs::parsePathWithCaller("/dev/fd/999", 5, outPid, outFd), ProcPathKind::None);
    EXPECT_EQ(ProcFs::parsePathWithCaller("/proc/self", 0, outPid, outFd), ProcPathKind::None);

    EXPECT_EQ(ProcFs::listPidFdEntry(childEntry->fds, 0U, name, sizeof(name), inode), 1LL);
    EXPECT_STREQ(name, "0");
    EXPECT_EQ(ProcFs::listPidFdEntry(childEntry->fds, 2U, name, sizeof(name), inode), 1LL);
    EXPECT_STREQ(name, "2");
    EXPECT_EQ(ProcFs::listPidFdEntry(childEntry->fds, 3U, name, sizeof(name), inode), 0LL);

    size_t pos = 0U;
    ProcFs::appendI64(buf, sizeof(buf), pos, -42LL);
    EXPECT_STREQ(buf, "-42");
}
