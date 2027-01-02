#include "victorios/fs/VfsCore.hpp"

#include <cstring>
#include <gtest/gtest.h>
#include <memory>
#include <string>
#include <vector>

using namespace victorios::abi;
using namespace victorios::fs;

namespace {

void writeOctalVfs(char* dst, size_t width, uint64_t value)
{
    std::memset(dst, '0', width - 1U);
    dst[width - 1U] = '\0';
    for (size_t i = width - 1U; i > 0U; --i) {
        dst[i - 1U] = static_cast<char>('0' + (value & 7ULL));
        value >>= 3U;
    }
}

std::vector<uint8_t> buildTestTar(const char* name, const std::string& body)
{
    std::vector<uint8_t> out(kTarBlockSize, 0U);
    TarHeader hdr {};
    std::memset(&hdr, 0, sizeof(hdr));
    std::strncpy(hdr.name, name, sizeof(hdr.name) - 1U);
    writeOctalVfs(hdr.mode, sizeof(hdr.mode), 0644ULL);
    writeOctalVfs(hdr.uid, sizeof(hdr.uid), 0ULL);
    writeOctalVfs(hdr.gid, sizeof(hdr.gid), 0ULL);
    writeOctalVfs(hdr.size, sizeof(hdr.size), body.size());
    writeOctalVfs(hdr.mtime, sizeof(hdr.mtime), 0ULL);
    std::memset(hdr.chksum, ' ', sizeof(hdr.chksum));
    hdr.typeflag = '0';
    std::memcpy(hdr.magic, "ustar", 6U);
    hdr.version[0] = '0';
    hdr.version[1] = '0';

    const auto* raw = reinterpret_cast<const uint8_t*>(&hdr);
    uint64_t sum    = 0ULL;
    for (size_t i = 0U; i < kTarBlockSize; ++i)
        sum += raw[i];
    writeOctalVfs(hdr.chksum, sizeof(hdr.chksum), sum);
    std::memcpy(out.data(), &hdr, sizeof(hdr));

    const size_t dataStart = out.size();
    out.resize(dataStart + kTarBlockSize, 0U);
    std::memcpy(out.data() + dataStart, body.data(), body.size());
    out.resize(out.size() + (2U * kTarBlockSize), 0U);
    return out;
}

} // namespace

TEST(VfsTest, NormalizesPathsMountsTarAndSupportsCreateReadWriteUnlink)
{
    char norm[kMaxVfsPathLen] {};
    size_t normLen = 0U;
    EXPECT_FALSE(VfsCore::normalizePath("", norm, sizeof(norm), normLen));
    EXPECT_FALSE(VfsCore::normalizePath("/etc", norm, 1U, normLen));
    EXPECT_FALSE(VfsCore::normalizePath("/toolong", norm, 4U, normLen));

    ASSERT_TRUE(VfsCore::normalizePath("///etc//./../etc/motd", norm, sizeof(norm), normLen));
    EXPECT_EQ(std::string(norm, normLen), "/etc/motd");
    ASSERT_TRUE(VfsCore::normalizePath("/../../", norm, sizeof(norm), normLen));
    EXPECT_EQ(std::string(norm, normLen), "/");

    auto vfsPtr  = std::make_unique<VfsCore>();
    VfsCore& vfs = *vfsPtr;
    vfs.initialize();

    const auto tar = buildTestTar("etc/motd", "Welcome to victorios M5\n");
    EXPECT_GE(vfs.mountTarArchive(tar), 1U);

    VfsStat st {};
    for (const char* dirPath :
        { "/bin", "/lib", "/usr/bin", "/usr/lib", "/usr/local", "/usr/local/bin", "/usr/local/lib" }) {
        ASSERT_EQ(vfs.stat(dirPath, st), 0LL);
        EXPECT_EQ(st.kind, NodeKind::Directory);
        EXPECT_EQ(st.mode, 0x1EDU);
    }
    EXPECT_EQ(vfs.stat("/usr/libexec/tests", st), kErrNoEnt);
    ASSERT_EQ(vfs.stat("/etc/motd", st), 0LL);
    EXPECT_EQ(st.kind, NodeKind::File);
    EXPECT_EQ(st.sizeBytes, 24ULL);
    EXPECT_EQ(vfs.stat("/missing", st), kErrNoEnt);
    ASSERT_EQ(vfs.stat("/dev/audio0", st), 0LL);
    EXPECT_EQ(st.kind, NodeKind::CharDevice);
    EXPECT_EQ(st.deviceKind, DeviceKind::Audio);
    EXPECT_EQ(st.mode, 0x1B0U);
    for (const char* gpuPath : { "/dev/gpu0", "/dev/gpu1", "/dev/gpu2", "/dev/gpu3", "/dev/ellesmere0" }) {
        ASSERT_EQ(vfs.stat(gpuPath, st), 0LL);
        EXPECT_EQ(st.kind, NodeKind::CharDevice);
        EXPECT_EQ(st.deviceKind, DeviceKind::Gpu);
        EXPECT_EQ(st.mode, 0x1B0U);
    }

    int32_t motdNode = -1;
    ASSERT_EQ(vfs.open("/etc/motd", kOpenReadOnly, motdNode), 0LL);
    EXPECT_FALSE(vfs.isConsoleNode(motdNode));

    uint8_t buf[32] {};
    EXPECT_EQ(vfs.read(motdNode, 0ULL, buf), 24LL);
    EXPECT_EQ(std::string(reinterpret_cast<const char*>(buf), 24U), "Welcome to victorios M5\n");
    EXPECT_EQ(vfs.read(motdNode, 100ULL, buf), 0LL);

    // Regular TAR-mounted files reject write opens and unlink attempts.
    int32_t badNode = -1;
    EXPECT_EQ(vfs.open("/etc/motd", kOpenWriteOnly, badNode), kErrPermission);
    EXPECT_EQ(vfs.unlink("/etc/motd"), kErrPermission);

    // System account databases in TAR mount writable inline copies.
    const auto passwdTar = buildTestTar("etc/passwd", "root:x:0:0:root:/root:/bin/sh\n");
    EXPECT_GE(vfs.mountTarArchive(passwdTar), 1U);
    int32_t passwdNode = -1;
    ASSERT_EQ(vfs.open("/etc/passwd", kOpenReadWrite | kOpenAppend, passwdNode), 0LL);
    const uint8_t extraUser[] = { 'u', ':', 'x', '\n' };
    EXPECT_EQ(vfs.write(passwdNode, 30ULL, extraUser), 4LL);

    // Console device reports true on isConsoleNode and echoes byte count on write.
    int32_t consoleNode = -1;
    ASSERT_EQ(vfs.open("/dev/console", kOpenWriteOnly, consoleNode), 0LL);
    EXPECT_TRUE(vfs.isConsoleNode(consoleNode));
    const uint8_t hello[] = { 'h', 'i' };
    EXPECT_EQ(vfs.write(consoleNode, 0ULL, hello), 2LL);
    EXPECT_EQ(vfs.unlink("/dev/console"), kErrPermission);

    // Writable /tmp file creation, write, truncate, directory checks, and unlink.
    ASSERT_EQ(vfs.mkdir("/tmp/sub"), 0LL);
    EXPECT_EQ(vfs.mkdir("/tmp/sub"), kErrExist);
    EXPECT_EQ(vfs.mkdir("/nope/sub"), kErrNoEnt);
    EXPECT_EQ(vfs.mkdir("/etc/motd/sub"), kErrNotDir);
    EXPECT_EQ(vfs.open("/tmp/sub", kOpenReadOnly, badNode), kErrIsDir);
    EXPECT_EQ(vfs.unlink("/tmp/sub"), kErrIsDir);

    int32_t tmpNode = -1;
    ASSERT_EQ(vfs.open("/tmp/sub/note.txt", kOpenCreate | kOpenReadWrite, tmpNode), 0LL);
    const uint8_t payload[] = { 'a', 'b', 'c', 'd' };
    EXPECT_EQ(vfs.write(tmpNode, 0ULL, payload), 4LL);
    EXPECT_EQ(vfs.write(tmpNode, kMaxInlineFileBytes, payload), kErrNoMem);
    ASSERT_EQ(vfs.open("/tmp/sub/note.txt", kOpenTrunc | kOpenReadWrite, tmpNode), 0LL);
    ASSERT_EQ(vfs.stat("/tmp/sub/note.txt", st), 0LL);
    EXPECT_EQ(st.sizeBytes, 0ULL);
    ASSERT_EQ(vfs.unlink("/tmp/sub/note.txt"), 0LL);
    EXPECT_EQ(vfs.open("/tmp/sub/note.txt", kOpenReadOnly, badNode), kErrNoEnt);

    ASSERT_EQ(vfs.mkfifo("/tmp/p0", 0644U), 0LL);
    EXPECT_EQ(vfs.mkfifo("/tmp/p0", 0644U), kErrExist);
    ASSERT_EQ(vfs.stat("/tmp/p0", st), 0LL);
    EXPECT_EQ(st.kind, NodeKind::Fifo);
    EXPECT_EQ(vfs.unlink("/tmp/p0"), 0LL);
}

TEST(VfsTest, ManagesPipePoolAndRejectsInvalidIndices)
{
    auto vfsPtr  = std::make_unique<VfsCore>();
    VfsCore& vfs = *vfsPtr;
    vfs.initialize();

    int32_t pipes[kMaxVfsPipes] {};
    for (size_t i = 0U; i < kMaxVfsPipes; ++i)
        ASSERT_EQ(vfs.createPipe(pipes[i]), 0LL);

    int32_t overflowPipe = -1;
    EXPECT_EQ(vfs.createPipe(overflowPipe), kErrNoMem);

    const uint8_t msg[3] = { 'x', 'y', 'z' };
    uint8_t out[4] {};
    EXPECT_EQ(vfs.pipeWrite(pipes[0], msg), 3LL);
    EXPECT_EQ(vfs.pipeRead(pipes[0], out), 3LL);
    EXPECT_EQ(out[1], 'y');

    ASSERT_EQ(vfs.pipeCloseWriter(pipes[0]), 0LL);
    ASSERT_EQ(vfs.pipeCloseReader(pipes[0]), 0LL);
    EXPECT_EQ(vfs.pipeCloseReader(pipes[0]), kErrBadCap);
    EXPECT_EQ(vfs.pipeRead(-1, out), kErrBadCap);
    EXPECT_EQ(vfs.pipeWrite(-1, msg), kErrBadCap);
    EXPECT_EQ(vfs.pipeCloseWriter(-1), kErrBadCap);

    // Freed pipe slot can be reallocated.
    ASSERT_EQ(vfs.createPipe(overflowPipe), 0LL);
    EXPECT_EQ(overflowPipe, pipes[0]);
    EXPECT_TRUE(vfs.pipeHasWriters(overflowPipe));
    ASSERT_EQ(vfs.pipeAddRef(overflowPipe, true), 0LL);
    ASSERT_EQ(vfs.pipeCloseWriter(overflowPipe), 0LL);
    EXPECT_TRUE(vfs.pipeHasWriters(overflowPipe));
    ASSERT_EQ(vfs.pipeCloseWriter(overflowPipe), 0LL);
    EXPECT_FALSE(vfs.pipeHasWriters(overflowPipe));
    EXPECT_EQ(vfs.pipeAddRef(-1, true), kErrBadCap);
}

TEST(VfsTest, ResolvesRelativePathsListsDirectoriesAndFollowsSymlinks)
{
    char out[kMaxVfsPathLen] {};
    size_t outLen = 0U;
    ASSERT_TRUE(VfsCore::resolvePath("/etc", "motd", out, sizeof(out), outLen));
    EXPECT_EQ(std::string(out, outLen), "/etc/motd");
    ASSERT_TRUE(VfsCore::resolvePath("/etc", "../bin/sh", out, sizeof(out), outLen));
    EXPECT_EQ(std::string(out, outLen), "/bin/sh");
    EXPECT_FALSE(VfsCore::resolvePath("/etc", "", out, sizeof(out), outLen));

    auto vfsPtr  = std::make_unique<VfsCore>();
    VfsCore& vfs = *vfsPtr;
    vfs.initialize();
    const auto tar = buildTestTar("etc/motd", "hello-m6\n");
    ASSERT_GE(vfs.mountTarArchive(tar), 1U);

    int32_t dirNode = -1;
    ASSERT_EQ(vfs.open("/etc", kOpenReadOnly | kOpenDirectory, dirNode), 0LL);
    VfsStat dirSt {};
    ASSERT_EQ(vfs.statNode(dirNode, dirSt), 0LL);
    EXPECT_EQ(dirSt.kind, NodeKind::Directory);
    EXPECT_EQ(vfs.statNode(-1, dirSt), kErrBadCap);

    char nodePathBuf[64] {};
    EXPECT_EQ(vfs.nodePath(dirNode, nodePathBuf, sizeof(nodePathBuf)), 4LL);
    EXPECT_EQ(std::string(nodePathBuf), "/etc");
    EXPECT_EQ(vfs.nodePath(-1, nodePathBuf, sizeof(nodePathBuf)), kErrBadCap);
    EXPECT_EQ(vfs.nodePath(dirNode, nullptr, sizeof(nodePathBuf)), kErrInvalidArg);
    EXPECT_EQ(vfs.nodePath(dirNode, nodePathBuf, 2U), kErrRange);

    char childName[64] {};
    VfsStat childSt {};
    ASSERT_GT(vfs.readDirEntry(dirNode, 0U, childName, sizeof(childName), childSt), 0LL);
    EXPECT_EQ(std::string(childName), "motd");
    EXPECT_EQ(vfs.readDirEntry(dirNode, 1U, childName, sizeof(childName), childSt), 0LL);
}

TEST(VfsTest, SupportsDevicesSymlinksRenameRmdirChmodTruncateLinkAndUnlinkedOpenRefs)
{
    auto vfsPtr  = std::make_unique<VfsCore>();
    VfsCore& vfs = *vfsPtr;
    vfs.initialize();

    int32_t nullNode = -1;
    int32_t zeroNode = -1;
    int32_t rtc0Node = -1;
    int32_t rtcNode  = -1;
    ASSERT_EQ(vfs.open("/dev/null", kOpenReadWrite, nullNode), 0LL);
    ASSERT_EQ(vfs.open("/dev/zero", kOpenReadWrite, zeroNode), 0LL);
    ASSERT_EQ(vfs.open("/dev/rtc0", kOpenReadOnly, rtc0Node), 0LL);
    ASSERT_EQ(vfs.open("/dev/rtc", kOpenReadOnly, rtcNode), 0LL);
    EXPECT_EQ(vfs.nodeDeviceKind(nullNode), DeviceKind::Null);
    EXPECT_EQ(vfs.nodeDeviceKind(zeroNode), DeviceKind::Zero);
    EXPECT_EQ(vfs.nodeDeviceKind(rtc0Node), DeviceKind::Rtc);
    EXPECT_EQ(vfs.nodeDeviceKind(rtcNode), DeviceKind::Rtc);
    int32_t ptmxNode   = -1;
    int32_t ptsDirNode = -1;
    ASSERT_EQ(vfs.open("/dev/ptmx", kOpenReadWrite, ptmxNode), 0LL);
    ASSERT_EQ(vfs.open("/dev/pts", kOpenReadOnly | kOpenDirectory, ptsDirNode), 0LL);
    EXPECT_EQ(vfs.nodeDeviceKind(ptmxNode), DeviceKind::Ptmx);
    EXPECT_EQ(vfs.closeNode(ptmxNode), 0LL);
    EXPECT_EQ(vfs.closeNode(ptsDirNode), 0LL);
    EXPECT_FALSE(vfs.isConsoleNode(nullNode));
    EXPECT_FALSE(vfs.isConsoleNode(rtc0Node));
    EXPECT_EQ(vfs.closeNode(rtc0Node), 0LL);
    EXPECT_EQ(vfs.closeNode(rtcNode), 0LL);

    uint8_t buf[8] { 1U, 2U, 3U, 4U };
    EXPECT_EQ(vfs.read(nullNode, 0ULL, buf), 0LL);
    EXPECT_EQ(vfs.write(nullNode, 0ULL, buf), 8LL);
    EXPECT_EQ(vfs.read(zeroNode, 0ULL, buf), 8LL);
    EXPECT_EQ(buf[0], 0U);
    EXPECT_EQ(vfs.write(zeroNode, 0ULL, buf), 8LL);

    ASSERT_EQ(vfs.mkdir("/tmp/d1"), 0LL);
    ASSERT_EQ(vfs.mkdir("/tmp/d2"), 0LL);
    int32_t f1 = -1;
    ASSERT_EQ(vfs.open("/tmp/d2/file.txt", kOpenCreate | kOpenExcl | kOpenReadWrite, f1, 0640U), 0LL);
    EXPECT_EQ(vfs.open("/tmp/d2/file.txt", kOpenCreate | kOpenExcl | kOpenReadWrite, f1), kErrExist);
    const uint8_t msg[] = "abcdef";
    ASSERT_EQ(vfs.write(f1, 0ULL, msg), 7LL);
    ASSERT_EQ(vfs.truncateNode(f1, 3ULL), 0LL);
    ASSERT_EQ(vfs.chmod("/tmp/d2/file.txt", 0600U), 0LL);

    VfsStat st {};
    ASSERT_EQ(vfs.stat("/tmp/d2/file.txt", st), 0LL);
    EXPECT_EQ(st.sizeBytes, 3ULL);
    EXPECT_EQ(st.mode, 0600U);

    ASSERT_EQ(vfs.symlink("../d2/file.txt", "/tmp/d1/sym"), 0LL);
    char targetBuf[64] {};
    ASSERT_EQ(vfs.readlink("/tmp/d1/sym", targetBuf, sizeof(targetBuf)), 14LL);
    EXPECT_EQ(std::string(targetBuf), "../d2/file.txt");

    VfsStat lst {};
    ASSERT_EQ(vfs.lstat("/tmp/d1/sym", lst), 0LL);
    EXPECT_EQ(lst.kind, NodeKind::Symlink);
    ASSERT_EQ(vfs.stat("/tmp/d1/sym", st), 0LL);
    EXPECT_EQ(st.kind, NodeKind::File);
    EXPECT_EQ(st.sizeBytes, 3ULL);

    ASSERT_EQ(vfs.addOpenRef(f1), 0LL);
    ASSERT_EQ(vfs.unlink("/tmp/d2/file.txt"), 0LL);
    EXPECT_EQ(vfs.stat("/tmp/d2/file.txt", st), kErrNoEnt);
    EXPECT_FALSE(vfs.isNodeUnused(f1));
    uint8_t rbuf[4] {};
    EXPECT_EQ(vfs.read(f1, 0ULL, rbuf), 3LL);
    EXPECT_EQ(vfs.closeNode(f1), 0LL);
    EXPECT_FALSE(vfs.isNodeUnused(f1));
    EXPECT_EQ(vfs.closeNode(f1), 0LL);
    EXPECT_TRUE(vfs.isNodeUnused(f1));

    int32_t dynNode = -1;
    ASSERT_EQ(vfs.open("/tmp/d2/big.bin", kOpenCreate | kOpenReadWrite, dynNode), 0LL);
    std::vector<uint8_t> dynBuf(8192U, 0U);
    ASSERT_TRUE(vfs.attachDynamicBuffer(dynNode, dynBuf.data(), dynBuf.size()));
    EXPECT_EQ(vfs.write(dynNode, 5000ULL, msg), 7LL);
    EXPECT_EQ(vfs.link("/tmp/d2/big.bin", "/tmp/d2/big2.bin"), 0LL);
    EXPECT_EQ(vfs.rename("/tmp/d2/big2.bin", "/tmp/d2/big3.bin"), 0LL);
    EXPECT_EQ(vfs.rmdir("/tmp/d2"), kErrNotEmpty);
    EXPECT_EQ(vfs.unlink("/tmp/d2/big.bin"), 0LL);
    EXPECT_EQ(vfs.unlink("/tmp/d2/big3.bin"), 0LL);
    EXPECT_EQ(vfs.closeNode(dynNode), 0LL);
    EXPECT_EQ(vfs.rmdir("/tmp/d2"), 0LL);
    EXPECT_EQ(vfs.unlink("/tmp/d1/sym"), 0LL);
    EXPECT_EQ(vfs.rmdir("/tmp/d1"), 0LL);

    int32_t regFd = -1;
    ASSERT_EQ(vfs.open("/tmp/reg.txt", kOpenCreate | kOpenReadWrite, regFd), 0LL);
    EXPECT_EQ(vfs.closeNode(regFd), 0LL);
    EXPECT_EQ(vfs.open("/tmp/reg.txt", kOpenReadOnly | kOpenDirectory, regFd), kErrNotDir);
    EXPECT_EQ(vfs.unlink("/tmp/reg.txt"), 0LL);

    int32_t pipeId = -1;
    ASSERT_EQ(vfs.createPipe(pipeId), 0LL);
    uint32_t events = 0U;
    EXPECT_EQ(vfs.pipePoll(-1, false, events), kErrBadCap);
    ASSERT_EQ(vfs.pipePoll(pipeId, false, events), 0LL);
    EXPECT_EQ(events, 0U);
    ASSERT_EQ(vfs.pipePoll(pipeId, true, events), 0LL);
    EXPECT_EQ(events, 0x04U);
    const uint8_t pByte = 'Z';
    EXPECT_EQ(vfs.pipeWrite(pipeId, victorios::types::Span<const uint8_t>(&pByte, 1U)), 1LL);
    ASSERT_EQ(vfs.pipePoll(pipeId, false, events), 0LL);
    EXPECT_EQ(events, 0x01U);
    ASSERT_EQ(vfs.pipeCloseWriter(pipeId), 0LL);
    ASSERT_EQ(vfs.pipePoll(pipeId, false, events), 0LL);
    EXPECT_EQ(events, 0x11U);
    ASSERT_EQ(vfs.pipeCloseReader(pipeId), 0LL);
    int32_t pipeId2 = -1;
    ASSERT_EQ(vfs.createPipe(pipeId2), 0LL);
    ASSERT_EQ(vfs.pipeCloseReader(pipeId2), 0LL);
    ASSERT_EQ(vfs.pipePoll(pipeId2, true, events), 0LL);
    EXPECT_EQ(events, 0x08U);
    ASSERT_EQ(vfs.pipeCloseWriter(pipeId2), 0LL);
}

TEST(VfsTest, UpdatesOwnershipAndTimestampsOnFilesSymlinksAndOpenNodes)
{
    auto vfs = std::make_unique<VfsCore>();
    vfs->initialize();

    int32_t fd = -1;
    ASSERT_EQ(vfs->open("/tmp/meta.txt", kOpenCreate | kOpenReadWrite, fd), 0LL);
    ASSERT_EQ(vfs->symlink("/tmp/meta.txt", "/tmp/meta.lnk"), 0LL);

    VfsStat st {};
    ASSERT_EQ(vfs->statNode(fd, st), 0LL);
    EXPECT_EQ(st.uid, 0U);
    EXPECT_EQ(st.gid, 0U);
    EXPECT_EQ(st.atimeSec, 0LL);
    EXPECT_EQ(st.mtimeSec, 0LL);
    EXPECT_EQ(st.ctimeSec, 0LL);

    // Partial chown updates uid only, then gid only, then symlink no-follow.
    ASSERT_EQ(vfs->chown("/tmp/meta.txt", 1000U, 0xFFFFFFFFU), 0LL);
    ASSERT_EQ(vfs->stat("/tmp/meta.txt", st), 0LL);
    EXPECT_EQ(st.uid, 1000U);
    EXPECT_EQ(st.gid, 0U);

    ASSERT_EQ(vfs->fchown(fd, 0xFFFFFFFFU, 2000U), 0LL);
    ASSERT_EQ(vfs->statNode(fd, st), 0LL);
    EXPECT_EQ(st.uid, 1000U);
    EXPECT_EQ(st.gid, 2000U);

    ASSERT_EQ(vfs->chown("/tmp/meta.lnk", 42U, 43U, false), 0LL);
    VfsStat lst {};
    ASSERT_EQ(vfs->lstat("/tmp/meta.lnk", lst), 0LL);
    EXPECT_EQ(lst.uid, 42U);
    EXPECT_EQ(lst.gid, 43U);
    ASSERT_EQ(vfs->stat("/tmp/meta.lnk", st), 0LL);
    EXPECT_EQ(st.uid, 1000U);
    EXPECT_EQ(st.gid, 2000U);

    // Timestamps: update both, then atime-only, then mtime-only, then omit-both.
    ASSERT_EQ(vfs->utimens("/tmp/meta.txt",
                  victorios::fs::UtimensSpec { .atimeSec = 1700000100LL,
                      .updateAtime                       = true,
                      .mtimeSec                          = 1700000200LL,
                      .updateMtime                       = true,
                      .ctimeSec                          = 1700000300LL }),
        0LL);
    ASSERT_EQ(vfs->stat("/tmp/meta.txt", st), 0LL);
    EXPECT_EQ(st.atimeSec, 1700000100LL);
    EXPECT_EQ(st.mtimeSec, 1700000200LL);
    EXPECT_EQ(st.ctimeSec, 1700000300LL);

    ASSERT_EQ(
        vfs->futimens(
            fd, victorios::fs::UtimensSpec { .atimeSec = 1700000400LL, .updateAtime = true, .ctimeSec = 1700000500LL }),
        0LL);
    ASSERT_EQ(vfs->statNode(fd, st), 0LL);
    EXPECT_EQ(st.atimeSec, 1700000400LL);
    EXPECT_EQ(st.mtimeSec, 1700000200LL);
    EXPECT_EQ(st.ctimeSec, 1700000500LL);

    ASSERT_EQ(
        vfs->utimens("/tmp/meta.lnk",
            victorios::fs::UtimensSpec { .mtimeSec = 1700000600LL, .updateMtime = true, .ctimeSec = 1700000700LL },
            false),
        0LL);
    ASSERT_EQ(vfs->lstat("/tmp/meta.lnk", lst), 0LL);
    EXPECT_EQ(lst.atimeSec, 0LL);
    EXPECT_EQ(lst.mtimeSec, 1700000600LL);
    EXPECT_EQ(lst.ctimeSec, 1700000700LL);

    ASSERT_EQ(
        vfs->futimens(fd, victorios::fs::UtimensSpec { .atimeSec = 1LL, .mtimeSec = 2LL, .ctimeSec = 9999999999LL }),
        0LL);
    ASSERT_EQ(vfs->statNode(fd, st), 0LL);
    EXPECT_EQ(st.ctimeSec, 1700000500LL);

    // Error paths.
    EXPECT_EQ(vfs->chown("/tmp/missing", 1U, 1U), kErrNoEnt);
    EXPECT_EQ(vfs->fchown(-1, 1U, 1U), kErrBadCap);
    EXPECT_EQ(vfs->fchown(500, 1U, 1U), kErrBadCap);
    const victorios::fs::UtimensSpec errSpec {
        .atimeSec = 1LL, .updateAtime = true, .mtimeSec = 1LL, .updateMtime = true, .ctimeSec = 1LL
    };
    EXPECT_EQ(vfs->utimens("/tmp/missing", errSpec), kErrNoEnt);
    EXPECT_EQ(vfs->futimens(-1, errSpec), kErrBadCap);
    EXPECT_EQ(vfs->futimens(500, errSpec), kErrBadCap);

    EXPECT_EQ(vfs->closeNode(fd), 0LL);
}

TEST(VfsTest, EnforcesDacStickyBitAndSetuidBitsForNonRootCallers)
{
    using victorios::sys::kAccessExec;
    using victorios::sys::kAccessRead;
    using victorios::sys::kAccessWrite;
    using victorios::sys::kModeSticky;
    using victorios::sys::ProcessCredentials;

    auto vfsPtr  = std::make_unique<VfsCore>();
    VfsCore& vfs = *vfsPtr;
    vfs.initialize();

    ProcessCredentials user = ProcessCredentials::root();
    user.uid                = 1000U;
    user.euid               = 1000U;
    user.suid               = 1000U;
    user.gid                = 100U;
    user.egid               = 100U;
    user.sgid               = 100U;

    // Root creates a 0600 file owned by root and a sticky world-writable directory.
    int32_t node = -1;
    ASSERT_EQ(vfs.open("/tmp/secret.txt", kOpenCreate | kOpenWriteOnly, node, 0600U), 0LL);
    ASSERT_EQ(vfs.closeNode(node), 0LL);
    ASSERT_EQ(vfs.mkdir("/tmp/sticky", victorios::sys::kRootCreds), 0LL);
    ASSERT_EQ(vfs.chmod("/tmp/sticky", 01777U), 0LL);
    VfsStat st {};
    ASSERT_EQ(vfs.stat("/tmp/sticky", st), 0LL);
    EXPECT_NE(st.mode & kModeSticky, 0U);

    // Non-root caller cannot read the 0600 root-owned file.
    int32_t denied = -1;
    EXPECT_EQ(vfs.open("/tmp/secret.txt", kOpenReadOnly, denied, 0644U, user), kErrPermission);
    EXPECT_EQ(vfs.open("/tmp/secret.txt", kOpenWriteOnly, denied, 0644U, user), kErrPermission);
    EXPECT_EQ(vfs.access("/tmp/secret.txt", user, kAccessRead | kAccessWrite), kErrPermission);
    EXPECT_EQ(vfs.access("/tmp/secret.txt", user, 0U), 0LL);
    EXPECT_EQ(vfs.access("/tmp/missing", user, kAccessRead), kErrNoEnt);

    // Owner perms apply after chown to the user; group bits apply via egid.
    ASSERT_EQ(vfs.chown("/tmp/secret.txt", 1000U, 100U, true, victorios::sys::kRootCreds), 0LL);
    EXPECT_EQ(vfs.open("/tmp/secret.txt", kOpenReadOnly, denied, 0644U, user), 0LL);
    ASSERT_EQ(vfs.closeNode(denied), 0LL);
    ASSERT_EQ(vfs.chmod("/tmp/secret.txt", 0040U), 0LL);
    EXPECT_EQ(vfs.open("/tmp/secret.txt", kOpenReadOnly, denied, 0644U, user), kErrPermission);

    // Non-root chmod clears setuid/setgid bits; root keeps them.
    ASSERT_EQ(vfs.chmod("/tmp/secret.txt", 06755U), 0LL);
    ASSERT_EQ(vfs.stat("/tmp/secret.txt", st), 0LL);
    EXPECT_NE(st.mode & 06000U, 0U);
    ASSERT_EQ(vfs.chmod("/tmp/secret.txt", 06755U, user), 0LL);
    ASSERT_EQ(vfs.stat("/tmp/secret.txt", st), 0LL);
    EXPECT_EQ(st.mode & 06000U, 0U);
    EXPECT_EQ(st.mode & 0777U, 0755U);

    // chown rules: non-root cannot change uid; owner can set own group only.
    EXPECT_EQ(vfs.chown("/tmp/secret.txt", 1001U, victorios::sys::kNoId, true, user), kErrPerm);
    EXPECT_EQ(vfs.chown("/tmp/secret.txt", victorios::sys::kNoId, 999U, true, user), kErrPerm);
    EXPECT_EQ(vfs.chown("/tmp/secret.txt", victorios::sys::kNoId, 100U, true, user), 0LL);

    // Sticky directory: only file owner, directory owner, or root can unlink.
    ASSERT_EQ(vfs.open("/tmp/sticky/other.txt", kOpenCreate | kOpenWriteOnly, node, 0666U), 0LL);
    ASSERT_EQ(vfs.closeNode(node), 0LL);
    EXPECT_EQ(vfs.unlink("/tmp/sticky/other.txt", user), kErrPermission);
    ProcessCredentials owner = user;
    owner.uid                = 0U;
    owner.euid               = 0U;
    EXPECT_EQ(vfs.unlink("/tmp/sticky/other.txt", owner), 0LL);

    // Directory without write permission rejects creation for non-root.
    ASSERT_EQ(vfs.mkdir("/tmp/nowrite", victorios::sys::kRootCreds), 0LL);
    ASSERT_EQ(vfs.chmod("/tmp/nowrite", 0555U), 0LL);
    EXPECT_EQ(vfs.open("/tmp/nowrite/x", kOpenCreate | kOpenWriteOnly, node, 0644U, user), kErrPermission);
    EXPECT_EQ(vfs.mkdir("/tmp/nowrite/d", user), kErrPermission);
    // Search permission denial on a parent blocks access.
    ASSERT_EQ(vfs.chmod("/tmp/nowrite", 0111U), 0LL);
    ASSERT_EQ(vfs.open("/tmp/nowrite/x", kOpenCreate | kOpenWriteOnly, node, 0644U, user), kErrPermission);
}

TEST(VfsTest, HardLinksShareOneInodeWithAccurateNlinkAndDev)
{
    auto vfsPtr  = std::make_unique<VfsCore>();
    VfsCore& vfs = *vfsPtr;
    vfs.initialize();

    int32_t a = -1;
    ASSERT_EQ(vfs.open("/tmp/a.txt", kOpenCreate | kOpenReadWrite, a, 0644U), 0LL);
    const uint8_t msg[] = "shared-bytes";
    ASSERT_EQ(vfs.write(a, 0ULL, victorios::types::Span<const uint8_t>(msg, 12U)), 12LL);
    ASSERT_EQ(vfs.link("/tmp/a.txt", "/tmp/b.txt"), 0LL);

    VfsStat sa {};
    VfsStat sb {};
    ASSERT_EQ(vfs.stat("/tmp/a.txt", sa), 0LL);
    ASSERT_EQ(vfs.stat("/tmp/b.txt", sb), 0LL);
    EXPECT_EQ(sa.inode, sb.inode);
    EXPECT_EQ(sa.nlink, 2U);
    EXPECT_EQ(sb.nlink, 2U);
    EXPECT_EQ(sa.dev, kVfsRamdiskDev);
    EXPECT_EQ(sb.dev, kVfsRamdiskDev);
    EXPECT_EQ(sa.sizeBytes, 12ULL);

    // Writes through one link are visible through the other.
    int32_t b = -1;
    ASSERT_EQ(vfs.open("/tmp/b.txt", kOpenReadWrite, b), 0LL);
    const uint8_t patch[] = "PATCH";
    ASSERT_EQ(vfs.write(b, 0ULL, victorios::types::Span<const uint8_t>(patch, 5U)), 5LL);
    uint8_t rbuf[16] {};
    EXPECT_EQ(vfs.read(a, 0ULL, victorios::types::Span<uint8_t>(rbuf, 12U)), 12LL);
    EXPECT_EQ(std::memcmp(rbuf, "PATCHd-bytes", 12U), 0);

    // Truncation through one link affects the shared inode.
    ASSERT_EQ(vfs.truncateNode(b, 4ULL), 0LL);
    ASSERT_EQ(vfs.stat("/tmp/a.txt", sa), 0LL);
    EXPECT_EQ(sa.sizeBytes, 4ULL);
    EXPECT_EQ(sa.nlink, 2U);

    // Unlinking one name drops nlink but keeps data while the other exists.
    const uint32_t sharedIno = sa.inode;
    ASSERT_EQ(vfs.unlink("/tmp/a.txt"), 0LL);
    EXPECT_EQ(vfs.stat("/tmp/a.txt", sa), kErrNoEnt);
    ASSERT_EQ(vfs.stat("/tmp/b.txt", sb), 0LL);
    EXPECT_EQ(sb.nlink, 1U);
    EXPECT_EQ(sb.inode, sharedIno);
    uint8_t rbuf2[8] {};
    EXPECT_EQ(vfs.read(b, 0ULL, victorios::types::Span<uint8_t>(rbuf2, 4U)), 4LL);

    // fstat through either descriptor reports the same inode.
    VfsStat fa {};
    ASSERT_EQ(vfs.statNode(a, fa), 0LL);
    EXPECT_EQ(fa.inode, sb.inode);
    EXPECT_EQ(fa.nlink, 1U);

    EXPECT_EQ(vfs.closeNode(a), 0LL);
    EXPECT_EQ(vfs.closeNode(b), 0LL);
    EXPECT_EQ(vfs.unlink("/tmp/b.txt"), 0LL);
    EXPECT_EQ(vfs.stat("/tmp/b.txt", sb), kErrNoEnt);
}

TEST(VfsTest, HardLinkUnlinkWhileOpenKeepsDataUntilLastClose)
{
    auto vfsPtr  = std::make_unique<VfsCore>();
    VfsCore& vfs = *vfsPtr;
    vfs.initialize();

    int32_t a = -1;
    ASSERT_EQ(vfs.open("/tmp/x", kOpenCreate | kOpenReadWrite, a), 0LL);
    const uint8_t msg[] = "keepme";
    ASSERT_EQ(vfs.write(a, 0ULL, victorios::types::Span<const uint8_t>(msg, 6U)), 6LL);
    ASSERT_EQ(vfs.link("/tmp/x", "/tmp/y"), 0LL);
    ASSERT_EQ(vfs.unlink("/tmp/x"), 0LL);
    ASSERT_EQ(vfs.unlink("/tmp/y"), 0LL);

    VfsStat st {};
    EXPECT_EQ(vfs.stat("/tmp/x", st), kErrNoEnt);
    EXPECT_EQ(vfs.stat("/tmp/y", st), kErrNoEnt);
    // The open descriptor still reads the shared inode.
    EXPECT_FALSE(vfs.isNodeUnused(a));
    uint8_t rbuf[8] {};
    EXPECT_EQ(vfs.read(a, 0ULL, victorios::types::Span<uint8_t>(rbuf, 6U)), 6LL);
    EXPECT_EQ(std::memcmp(rbuf, "keepme", 6U), 0);
    VfsStat fst {};
    ASSERT_EQ(vfs.statNode(a, fst), 0LL);
    EXPECT_EQ(fst.nlink, 0U);
    EXPECT_EQ(fst.sizeBytes, 6ULL);
    EXPECT_EQ(vfs.closeNode(a), 0LL);
    EXPECT_TRUE(vfs.isNodeUnused(a));
}

TEST(VfsTest, HardLinkToDirectoryFailsAndRenameKeepsSharedInode)
{
    auto vfsPtr  = std::make_unique<VfsCore>();
    VfsCore& vfs = *vfsPtr;
    vfs.initialize();
    ASSERT_EQ(vfs.mkdir("/tmp/dir"), 0LL);
    EXPECT_EQ(vfs.link("/tmp/dir", "/tmp/dir2"), kErrPermission);

    int32_t f = -1;
    ASSERT_EQ(vfs.open("/tmp/f", kOpenCreate | kOpenReadWrite, f), 0LL);
    const uint8_t msg[] = "v1";
    ASSERT_EQ(vfs.write(f, 0ULL, victorios::types::Span<const uint8_t>(msg, 2U)), 2LL);
    ASSERT_EQ(vfs.link("/tmp/f", "/tmp/g"), 0LL);
    ASSERT_EQ(vfs.rename("/tmp/g", "/tmp/h"), 0LL);
    VfsStat s1 {};
    VfsStat s2 {};
    ASSERT_EQ(vfs.stat("/tmp/f", s1), 0LL);
    ASSERT_EQ(vfs.stat("/tmp/h", s2), 0LL);
    EXPECT_EQ(s1.inode, s2.inode);
    EXPECT_EQ(s1.nlink, 2U);
    // Renaming onto the other link removes one entry.
    ASSERT_EQ(vfs.rename("/tmp/h", "/tmp/f"), 0LL);
    EXPECT_EQ(vfs.stat("/tmp/h", s2), kErrNoEnt);
    ASSERT_EQ(vfs.stat("/tmp/f", s1), 0LL);
    EXPECT_EQ(s1.nlink, 1U);
    EXPECT_EQ(vfs.closeNode(f), 0LL);
    EXPECT_EQ(vfs.unlink("/tmp/f"), 0LL);
    EXPECT_EQ(vfs.rmdir("/tmp/dir"), 0LL);
}

TEST(VfsTest, ConfinesSymlinksWithinChrootDirectory)
{
    auto vfsPtr  = std::make_unique<VfsCore>();
    VfsCore& vfs = *vfsPtr;
    vfs.initialize();
    ASSERT_EQ(vfs.mkdir("/jail"), 0LL);
    ASSERT_EQ(vfs.mkdir("/jail/etc"), 0LL);
    ASSERT_EQ(vfs.mkdir("/jail/sub"), 0LL);
    int32_t jailedFile = -1;
    ASSERT_EQ(vfs.open("/jail/etc/data", kOpenCreate | kOpenReadWrite, jailedFile), 0LL);
    const uint8_t inside[] = "jail";
    ASSERT_EQ(vfs.write(jailedFile, 0ULL, victorios::types::Span<const uint8_t>(inside, 4U)), 4LL);
    ASSERT_EQ(vfs.closeNode(jailedFile), 0LL);
    int32_t hostFile = -1;
    ASSERT_EQ(vfs.open("/secret", kOpenCreate | kOpenReadWrite, hostFile), 0LL);
    const uint8_t outside[] = "host";
    ASSERT_EQ(vfs.write(hostFile, 0ULL, victorios::types::Span<const uint8_t>(outside, 4U)), 4LL);
    ASSERT_EQ(vfs.closeNode(hostFile), 0LL);

    ASSERT_EQ(vfs.symlink("/etc/data", "/jail/abslink"), 0LL);
    ASSERT_EQ(vfs.symlink("/secret", "/jail/escapeabs"), 0LL);
    ASSERT_EQ(vfs.symlink("../../../secret", "/jail/sub/escaperel"), 0LL);

    vfs.setChrootDir("/jail");
    EXPECT_TRUE(vfs.isPathWithinChroot("/jail/etc/data"));
    EXPECT_FALSE(vfs.isPathWithinChroot("/secret"));
    EXPECT_FALSE(vfs.isPathWithinChroot("/jail2/file"));

    VfsStat st {};
    EXPECT_EQ(vfs.stat("/jail/abslink", st), 0LL);
    EXPECT_EQ(st.sizeBytes, 4U);
    EXPECT_EQ(vfs.stat("/jail/escapeabs", st), kErrNoEnt);
    EXPECT_EQ(vfs.stat("/jail/sub/escaperel", st), kErrNoEnt);
    EXPECT_EQ(vfs.stat("/secret", st), kErrNoEnt);
    EXPECT_EQ(vfs.mkdir("/escape"), kErrNoEnt);
    int32_t escapeFd = -1;
    EXPECT_EQ(vfs.open("/escape2", kOpenCreate | kOpenReadWrite, escapeFd), kErrNoEnt);

    vfs.setChrootDir("");
    EXPECT_EQ(vfs.stat("/secret", st), 0LL);
}

TEST(VfsTest, EnforcesTmpStickyRtcModeAndClearsSetuidOnWriteTruncateChown)
{
    auto vfsPtr  = std::make_unique<VfsCore>();
    VfsCore& vfs = *vfsPtr;
    vfs.initialize();

    VfsStat st {};
    ASSERT_EQ(vfs.stat("/tmp", st), 0LL);
    EXPECT_EQ(st.mode, 01777U);
    ASSERT_EQ(vfs.stat("/dev/rtc0", st), 0LL);
    EXPECT_EQ(st.mode, 0644U);
    ASSERT_EQ(vfs.stat("/dev/rtc", st), 0LL);
    EXPECT_EQ(st.mode, 0644U);

    victorios::sys::ProcessCredentials user {};
    user.uid  = 1000U;
    user.euid = 1000U;
    user.suid = 1000U;
    user.gid  = 1000U;
    user.egid = 1000U;
    user.sgid = 1000U;

    int32_t rtcFd = -1;
    EXPECT_EQ(vfs.open("/dev/rtc0", kOpenWriteOnly, rtcFd, 0U, user), kErrPermission);
    EXPECT_EQ(vfs.open("/dev/rtc", kOpenWriteOnly, rtcFd, 0U, user), kErrPermission);

    int32_t fd = -1;
    ASSERT_EQ(vfs.open("/tmp/suid.bin", kOpenCreate | kOpenReadWrite, fd, 06755U), 0LL);
    ASSERT_EQ(vfs.chmod("/tmp/suid.bin", 06755U), 0LL);
    ASSERT_EQ(vfs.chown("/tmp/suid.bin", 1000U, 1000U), 0LL);
    ASSERT_EQ(vfs.stat("/tmp/suid.bin", st), 0LL);
    EXPECT_EQ(st.mode & 06000U, 0U);

    ASSERT_EQ(vfs.chmod("/tmp/suid.bin", 06755U), 0LL);
    const uint8_t b = 0x5AU;
    ASSERT_EQ(vfs.write(fd, 0ULL, victorios::types::Span<const uint8_t>(&b, 1U), user), 1LL);
    ASSERT_EQ(vfs.stat("/tmp/suid.bin", st), 0LL);
    EXPECT_EQ(st.mode & 06000U, 0U);

    ASSERT_EQ(vfs.chmod("/tmp/suid.bin", 06755U), 0LL);
    ASSERT_EQ(vfs.truncateNode(fd, 0ULL, user), 0LL);
    ASSERT_EQ(vfs.stat("/tmp/suid.bin", st), 0LL);
    EXPECT_EQ(st.mode & 06000U, 0U);
    ASSERT_EQ(vfs.closeNode(fd), 0LL);

    // Non-root O_TRUNC open also strips setuid/setgid.
    ASSERT_EQ(vfs.chmod("/tmp/suid.bin", 06755U), 0LL);
    int32_t truncFd = -1;
    ASSERT_EQ(vfs.open("/tmp/suid.bin", kOpenWriteOnly | kOpenTrunc, truncFd, 0U, user), 0LL);
    ASSERT_EQ(vfs.stat("/tmp/suid.bin", st), 0LL);
    EXPECT_EQ(st.mode & 06000U, 0U);
    ASSERT_EQ(vfs.closeNode(truncFd), 0LL);
}

TEST(VfsTest, EnforcesStatSearchPermSubtreeRenameAndCycleRejection)
{
    auto vfsPtr  = std::make_unique<VfsCore>();
    VfsCore& vfs = *vfsPtr;
    vfs.initialize();

    victorios::sys::ProcessCredentials user {};
    user.uid  = 1000U;
    user.euid = 1000U;
    user.suid = 1000U;
    user.gid  = 1000U;
    user.egid = 1000U;
    user.sgid = 1000U;

    ASSERT_EQ(vfs.mkdir("/shared"), 0LL);
    ASSERT_EQ(vfs.chmod("/shared", 0777U), 0LL);
    ASSERT_EQ(vfs.mkdir("/shared/vault"), 0LL);
    ASSERT_EQ(vfs.chmod("/shared/vault", 0700U), 0LL);
    int32_t fd = -1;
    ASSERT_EQ(vfs.open("/shared/vault/secret", kOpenCreate | kOpenReadWrite, fd, 0644U), 0LL);
    ASSERT_EQ(vfs.closeNode(fd), 0LL);
    ASSERT_EQ(vfs.symlink("/shared/vault/secret", "/shared/vault/link"), 0LL);

    // stat, lstat, and readlink enforce +x search permission on /shared/vault.
    VfsStat st {};
    char target[64] {};
    EXPECT_EQ(vfs.stat("/shared/vault/secret", st, user), kErrPermission);
    EXPECT_EQ(vfs.lstat("/shared/vault/link", st, user), kErrPermission);
    EXPECT_EQ(vfs.readlink("/shared/vault/link", target, sizeof(target), user), kErrPermission);

    // Cycle rename into own subdirectory fails with EINVAL.
    ASSERT_EQ(vfs.mkdir("/shared/vault/sub"), 0LL);
    EXPECT_EQ(vfs.rename("/shared/vault", "/shared/vault/sub/moved"), kErrInvalidArg);

    // Renaming /shared/vault rewrites all descendant paths so old paths do not orphan 0644 children.
    ASSERT_EQ(vfs.rename("/shared/vault", "/shared/moved_vault", user), 0LL);
    EXPECT_EQ(vfs.stat("/shared/vault/secret", st, user), kErrNoEnt);
    EXPECT_EQ(vfs.open("/shared/vault/secret", kOpenReadOnly, fd, 0U, user), kErrNoEnt);
    EXPECT_EQ(vfs.stat("/shared/moved_vault/secret", st, user), kErrPermission);
    EXPECT_EQ(vfs.stat("/shared/moved_vault/secret", st), 0LL);
    EXPECT_EQ(vfs.stat("/shared/moved_vault/sub", st), 0LL);
}
