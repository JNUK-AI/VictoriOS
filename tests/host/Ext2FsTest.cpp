#include "victorios/fs/Ext2Fs.hpp"
#include "victorios/hal/AhciBlock.hpp"
#include "victorios/hal/LocalApic.hpp"

#include <cstdio>
#include <cstring>
#include <gtest/gtest.h>
#include <vector>

namespace {

using namespace victorios::fs;

class MockBlockDevice {
public:
    explicit MockBlockDevice(size_t sectorCount)
        : m_sectors(sectorCount * 512U, 0U)
        , m_sectorCount(sectorCount)
    {
    }

    bool readSectors(uint64_t lba, uint32_t count, victorios::types::Span<uint8_t> dst) noexcept
    {
        if (!m_initialized || lba + count > m_sectorCount || dst.size() < count * 512U)
            return false;
        std::memcpy(dst.data(), m_sectors.data() + lba * 512U, count * 512U);
        return true;
    }

    bool writeSectors(uint64_t lba, uint32_t count, victorios::types::Span<const uint8_t> src) noexcept
    {
        if (!m_initialized || lba + count > m_sectorCount || src.size() < count * 512U)
            return false;
        std::memcpy(m_sectors.data() + lba * 512U, src.data(), count * 512U);
        return true;
    }

    bool flush() noexcept
    {
        ++m_flushCount;
        return m_initialized;
    }

    uint64_t sectorCount() const noexcept
    {
        return m_sectorCount;
    }
    bool isInitialized() const noexcept
    {
        return m_initialized;
    }

    void setInitialized(bool v) noexcept
    {
        m_initialized = v;
    }
    uint32_t flushCount() const noexcept
    {
        return m_flushCount;
    }
    std::vector<uint8_t>& raw() noexcept
    {
        return m_sectors;
    }

private:
    std::vector<uint8_t> m_sectors;
    uint64_t m_sectorCount { 0ULL };
    uint32_t m_flushCount { 0U };
    bool m_initialized { true };
};

static_assert(BlockDevice<MockBlockDevice>);
static_assert(BlockDevice<victorios::hal::AhciBlock<victorios::hal::VolatileMmio>>);

void put16(uint8_t* p, size_t off, uint16_t v)
{
    p[off]      = static_cast<uint8_t>(v & 0xFFU);
    p[off + 1U] = static_cast<uint8_t>((v >> 8U) & 0xFFU);
}

void put32(uint8_t* p, size_t off, uint32_t v)
{
    p[off]      = static_cast<uint8_t>(v & 0xFFU);
    p[off + 1U] = static_cast<uint8_t>((v >> 8U) & 0xFFU);
    p[off + 2U] = static_cast<uint8_t>((v >> 16U) & 0xFFU);
    p[off + 3U] = static_cast<uint8_t>((v >> 24U) & 0xFFU);
}

void markBitmap(uint8_t* bmp, uint32_t bit)
{
    bmp[bit >> 3U] |= static_cast<uint8_t>(1U << (bit & 7U));
}

// Formats a 256-block (1024-byte block) ext2 volume in-memory matching mkfs.ext2 rev1 defaults.
MockBlockDevice makeFormattedExt2(uint32_t blocksCount = 256U, uint32_t inodesCount = 64U)
{
    MockBlockDevice dev(blocksCount * 2U); // 1024B blocks = 2 sectors/block
    auto* img = dev.raw().data();

    // Superblock at byte 1024 (block 1):
    // Layout: block 0 boot, block 1 SB, block 2 BGDT, block 3 blk bmp, block 4 ino bmp,
    // blocks 5..12 inode table (64 * 128 = 8192 = 8 blocks), block 13 root dir data block.
    constexpr uint32_t kFirstDataBlock = 1U;
    constexpr uint32_t kBlockBmp       = 3U;
    constexpr uint32_t kInoBmp         = 4U;
    constexpr uint32_t kInoTbl         = 5U;
    constexpr uint32_t kInoTblBlocks   = 8U;
    constexpr uint32_t kRootDataBlk    = kInoTbl + kInoTblBlocks; // 13
    const uint32_t usedBlocks          = 13U; // blocks 1..13 (bit 0..12)
    const uint32_t freeBlocks          = (blocksCount - kFirstDataBlock) - usedBlocks;
    const uint32_t freeInodes          = inodesCount - 10U; // inodes 1..10 reserved+root

    uint8_t* sb = img + 1024U;
    put32(sb, 0x00U, inodesCount);
    put32(sb, 0x04U, blocksCount);
    put32(sb, 0x0CU, freeBlocks);
    put32(sb, 0x10U, freeInodes);
    put32(sb, 0x14U, kFirstDataBlock);
    put32(sb, 0x18U, 0U); // 1024-byte blocks
    put32(sb, 0x20U, 8192U);
    put32(sb, 0x28U, inodesCount);
    put16(sb, 0x38U, kExt2Magic);
    put16(sb, 0x3AU, kExt2StateValid);
    put32(sb, 0x4CU, 1U); // rev 1
    put32(sb, 0x54U, 11U);
    put16(sb, 0x58U, 128U);
    put32(sb, 0x60U, kExt2IncompatFileType);

    // Group 0 descriptor at block 2 (offset 2048).
    uint8_t* gd = img + 2U * 1024U;
    put32(gd, 0x00U, kBlockBmp);
    put32(gd, 0x04U, kInoBmp);
    put32(gd, 0x08U, kInoTbl);
    put16(gd, 0x0CU, static_cast<uint16_t>(freeBlocks));
    put16(gd, 0x0EU, static_cast<uint16_t>(freeInodes));
    put16(gd, 0x10U, 1U); // root dir

    uint8_t* bbmp = img + kBlockBmp * 1024U;
    for (uint32_t blk = 1U; blk <= kRootDataBlk; ++blk)
        markBitmap(bbmp, blk - kFirstDataBlock);

    uint8_t* ibmp = img + kInoBmp * 1024U;
    for (uint32_t idx = 0U; idx < 10U; ++idx)
        markBitmap(ibmp, idx);

    // Inode 2 (root directory) at inode table + 128.
    uint8_t* rootInode = img + kInoTbl * 1024U + 128U;
    put16(rootInode, 0x00U, static_cast<uint16_t>(kExt2ModeDir | 0755U));
    put32(rootInode, 0x04U, 1024U);
    put16(rootInode, 0x1AU, 2U);
    put32(rootInode, 0x1CU, 2U); // 1 block = 2 sectors
    put32(rootInode, 0x28U, kRootDataBlk);

    // Root directory entries: "." and "..".
    uint8_t* rdir = img + kRootDataBlk * 1024U;
    put32(rdir, 0U, kExt2RootInode);
    put16(rdir, 4U, 12U);
    rdir[6] = 1U;
    rdir[7] = kExt2FtDir;
    rdir[8] = '.';

    put32(rdir, 12U, kExt2RootInode);
    put16(rdir, 16U, 1012U);
    rdir[18] = 2U;
    rdir[19] = kExt2FtDir;
    rdir[20] = '.';
    rdir[21] = '.';

    return dev;
}

} // namespace

TEST(Ext2FsTest, PersistsIndirectFilesTruncatesAndMaintainsStatFs)
{
    MockBlockDevice dev = makeFormattedExt2(256U, 64U);
    Ext2Fs<MockBlockDevice> fs;

    Ext2StatFs sfs {};
    EXPECT_EQ(fs.statFs(sfs), victorios::abi::kErrNoDev);
    ASSERT_TRUE(fs.mount(dev));
    ASSERT_TRUE(fs.isMounted());
    ASSERT_EQ(fs.statFs(sfs), 0LL);
    EXPECT_EQ(sfs.blockSize, 1024U);
    const uint64_t initialFreeBlocks = sfs.freeBlocks;
    const uint64_t initialFreeInodes = sfs.freeInodes;

    // Create and write a 15 KiB file spanning direct blocks (0..11) + singly-indirect (12..14).
    uint32_t ino = 0U;
    ASSERT_EQ(fs.openPath("/big.bin", kOpenCreate | kOpenExcl | kOpenReadWrite, 0644U, ino), 0LL);
    EXPECT_EQ(fs.openPath("/big.bin", kOpenCreate | kOpenExcl | kOpenReadWrite, 0644U, ino), victorios::abi::kErrExist);

    std::vector<uint8_t> payload(15U * 1024U, 0U);
    for (size_t i = 0U; i < payload.size(); ++i)
        payload[i] = static_cast<uint8_t>((i * 7U + 3U) & 0xFFU);
    ASSERT_EQ(fs.writeInode(ino, 0ULL, victorios::types::Span<const uint8_t>(payload.data(), payload.size())),
        static_cast<int64_t>(payload.size()));
    ASSERT_TRUE(fs.sync());
    EXPECT_GE(dev.flushCount(), 1U);

    // Unmount and remount cleanly from disk blocks to confirm persistence.
    fs.unmount();
    EXPECT_FALSE(fs.isMounted());
    ASSERT_TRUE(fs.mount(dev));

    VfsStat st {};
    ASSERT_EQ(fs.stat("/big.bin", st), 0LL);
    EXPECT_EQ(st.kind, NodeKind::File);
    EXPECT_EQ(st.sizeBytes, payload.size());

    uint32_t reopened = 0U;
    ASSERT_EQ(fs.openPath("/big.bin", kOpenReadOnly, 0U, reopened), 0LL);
    std::vector<uint8_t> readBack(payload.size(), 0U);
    ASSERT_EQ(fs.readInode(reopened, 0ULL, victorios::types::Span<uint8_t>(readBack.data(), readBack.size())),
        static_cast<int64_t>(payload.size()));
    EXPECT_EQ(readBack, payload);

    // Truncate back to 512 bytes (frees indirect block + blocks 1..14) then delete.
    ASSERT_EQ(fs.truncateInode(reopened, 512ULL), 0LL);
    ASSERT_EQ(fs.stat("/big.bin", st), 0LL);
    EXPECT_EQ(st.sizeBytes, 512ULL);

    ASSERT_EQ(fs.unlink("/big.bin"), 0LL);
    ASSERT_EQ(fs.statFs(sfs), 0LL);
    EXPECT_EQ(sfs.freeBlocks, initialFreeBlocks);
    EXPECT_EQ(sfs.freeInodes, initialFreeInodes);
}

TEST(Ext2FsTest, ManagesDirectoriesRenamesHardLinksSymlinksAndChmod)
{
    MockBlockDevice dev = makeFormattedExt2(256U, 64U);
    Ext2Fs<MockBlockDevice> fs;
    ASSERT_TRUE(fs.mount(dev));

    ASSERT_EQ(fs.mkdir("/dirA"), 0LL);
    ASSERT_EQ(fs.mkdir("/dirA/sub"), 0LL);
    ASSERT_EQ(fs.mkdir("/dirB"), 0LL);
    EXPECT_EQ(fs.rmdir("/dirA"), victorios::abi::kErrNotEmpty);

    uint32_t fIno = 0U;
    ASSERT_EQ(fs.openPath("/dirA/sub/f.txt", kOpenCreate | kOpenReadWrite, 0600U, fIno), 0LL);
    const char text[] = "persist-link";
    ASSERT_EQ(fs.writeInode(fIno, 0ULL,
                  victorios::types::Span<const uint8_t>(reinterpret_cast<const uint8_t*>(text), sizeof(text) - 1U)),
        static_cast<int64_t>(sizeof(text) - 1U));

    // Rename directory across parents and verify child accessibility + chmod.
    ASSERT_EQ(fs.rename("/dirA/sub", "/dirB/moved"), 0LL);
    ASSERT_EQ(fs.chmod("/dirB/moved/f.txt", 0750U), 0LL);
    VfsStat fst {};
    ASSERT_EQ(fs.stat("/dirB/moved/f.txt", fst), 0LL);
    EXPECT_EQ(fst.mode, 0750U);

    // Hard link & unlink preserve file content while link count > 0.
    ASSERT_EQ(fs.link("/dirB/moved/f.txt", "/hard.txt"), 0LL);
    VfsStat hst {};
    ASSERT_EQ(fs.stat("/hard.txt", hst), 0LL);
    VfsStat ost {};
    ASSERT_EQ(fs.stat("/dirB/moved/f.txt", ost), 0LL);
    EXPECT_EQ(hst.inode, ost.inode);
    EXPECT_EQ(hst.nlink, 2U);
    EXPECT_EQ(hst.dev, kExt2Dev);
    EXPECT_EQ(fs.unlink("/dirB/moved/f.txt"), 0LL);
    uint8_t buf[32] {};
    uint32_t hardIno = 0U;
    ASSERT_EQ(fs.openPath("/hard.txt", kOpenReadOnly, 0U, hardIno), 0LL);
    ASSERT_EQ(fs.readInode(hardIno, 0ULL, victorios::types::Span<uint8_t>(buf, sizeof(buf))),
        static_cast<int64_t>(sizeof(text) - 1U));
    EXPECT_EQ(std::memcmp(buf, text, sizeof(text) - 1U), 0);
    ASSERT_EQ(fs.stat("/hard.txt", hst), 0LL);
    EXPECT_EQ(hst.nlink, 1U);
    EXPECT_EQ(hst.dev, kExt2Dev);

    // Fast symlink (<=60 bytes) and block symlink (>60 bytes).
    ASSERT_EQ(fs.symlink("/hard.txt", "/fast.lnk"), 0LL);
    const std::string longTarget = "/dirB/moved/../../hard.txt_padding_012345678901234567890123456789012345";
    ASSERT_EQ(fs.symlink(victorios::types::StringView(longTarget.data(), longTarget.size()), "/long.lnk"), 0LL);

    VfsStat lst {};
    ASSERT_EQ(fs.lstat("/fast.lnk", lst), 0LL);
    EXPECT_EQ(lst.kind, NodeKind::Symlink);
    ASSERT_EQ(fs.stat("/fast.lnk", fst), 0LL);
    EXPECT_EQ(fst.kind, NodeKind::File);

    char linkBuf[256] {};
    const int64_t l1 = fs.readlink("/fast.lnk", linkBuf, sizeof(linkBuf));
    ASSERT_EQ(l1, 9LL);
    EXPECT_EQ(std::string(linkBuf, static_cast<size_t>(l1)), "/hard.txt");
    const int64_t l2 = fs.readlink("/long.lnk", linkBuf, sizeof(linkBuf));
    ASSERT_EQ(l2, static_cast<int64_t>(longTarget.size()));
    EXPECT_EQ(std::string(linkBuf, static_cast<size_t>(l2)), longTarget);

    // Symlink loop triggers ELOOP cleanly.
    ASSERT_EQ(fs.symlink("/loopB", "/loopA"), 0LL);
    ASSERT_EQ(fs.symlink("/loopA", "/loopB"), 0LL);
    EXPECT_EQ(fs.stat("/loopA", fst), victorios::abi::kErrLoop);

    // ReadDir skips "." and ".." and enumerates children returning copied byte length.
    char childName[64] {};
    VfsStat childStat {};
    size_t count = 0U;
    for (;;) {
        const int64_t rc = fs.readDir(kExt2RootInode, count, childName, sizeof(childName), childStat);
        if (rc == 0LL)
            break;
        ASSERT_GT(rc, 0LL);
        EXPECT_EQ(static_cast<size_t>(rc), std::strlen(childName));
        ++count;
    }
    EXPECT_GE(count, 4U);

    // Cleanup empty directories & links.
    ASSERT_EQ(fs.rmdir("/dirB/moved"), 0LL);
    ASSERT_EQ(fs.rmdir("/dirB"), 0LL);
    ASSERT_EQ(fs.rmdir("/dirA"), 0LL);
    ASSERT_EQ(fs.unlink("/fast.lnk"), 0LL);
    ASSERT_EQ(fs.unlink("/long.lnk"), 0LL);
    ASSERT_EQ(fs.unlink("/hard.txt"), 0LL);
}

TEST(Ext2FsTest, HandlesInvalidSuperblockAndMalformedOperations)
{
    MockBlockDevice badDev(16U);
    Ext2Fs<MockBlockDevice> fs;
    EXPECT_FALSE(fs.mount(badDev)); // Zero magic rejected
    badDev.setInitialized(false);
    EXPECT_FALSE(fs.mount(badDev));

    MockBlockDevice dev = makeFormattedExt2(64U, 32U);
    ASSERT_TRUE(fs.mount(dev));
    VfsStat st {};
    EXPECT_EQ(fs.stat("/does/not/exist", st), victorios::abi::kErrNoEnt);
    EXPECT_EQ(fs.openPath("/does/not/exist", kOpenReadOnly, 0U, st.inode), victorios::abi::kErrNoEnt);
    EXPECT_EQ(fs.unlink("/"), victorios::abi::kErrIsDir);
    EXPECT_EQ(fs.rmdir("/"), victorios::abi::kErrBusy);

    // Exercise unmounted errors cleanly.
    Ext2Fs<MockBlockDevice> unmounted;
    EXPECT_FALSE(unmounted.sync());
    EXPECT_EQ(unmounted.stat("/", st), victorios::abi::kErrIo);
    EXPECT_EQ(unmounted.openPath("/", kOpenReadOnly, 0U, st.inode), victorios::abi::kErrIo);
    uint8_t byteBuf[16] {};
    EXPECT_EQ(unmounted.readInode(2U, 0ULL, victorios::types::Span<uint8_t>(byteBuf, sizeof(byteBuf))),
        victorios::abi::kErrIo);
    EXPECT_EQ(
        unmounted.writeInode(2U, 0ULL, victorios::types::Span<const uint8_t>(byteBuf, 1U)), victorios::abi::kErrIo);
    EXPECT_EQ(unmounted.truncateInode(2U, 0ULL), victorios::abi::kErrIo);
    EXPECT_EQ(unmounted.mkdir("/x"), victorios::abi::kErrIo);
    EXPECT_EQ(unmounted.unlink("/x"), victorios::abi::kErrIo);
    EXPECT_EQ(unmounted.rmdir("/x"), victorios::abi::kErrIo);
    EXPECT_EQ(unmounted.rename("/x", "/y"), victorios::abi::kErrIo);
    EXPECT_EQ(unmounted.link("/x", "/y"), victorios::abi::kErrIo);
    EXPECT_EQ(unmounted.symlink("/x", "/y"), victorios::abi::kErrIo);
    char lbuf[16] {};
    EXPECT_EQ(unmounted.readlink("/x", lbuf, sizeof(lbuf)), victorios::abi::kErrIo);
    EXPECT_EQ(unmounted.chmodInode(2U, 0644U), victorios::abi::kErrIo);
    EXPECT_EQ(unmounted.readDir(2U, 0U, lbuf, sizeof(lbuf), st), victorios::abi::kErrIo);
}

TEST(Ext2FsTest, CoversEdgeCasesSparseReadsDirGrowthAndRenames)
{
    MockBlockDevice dev = makeFormattedExt2(512U, 128U);
    Ext2Fs<MockBlockDevice> fs;
    ASSERT_TRUE(fs.mount(dev));

    uint32_t rootIno = 0U;
    ASSERT_EQ(fs.openPath("/", kOpenReadOnly, 0U, rootIno), 0LL);
    EXPECT_EQ(rootIno, kExt2RootInode);
    EXPECT_EQ(fs.openPath("/", kOpenWriteOnly, 0U, rootIno), victorios::abi::kErrIsDir);

    uint32_t fIno = 0U;
    ASSERT_EQ(fs.openPath("/sparse.bin", kOpenCreate | kOpenReadWrite, 0644U, fIno), 0LL);
    EXPECT_EQ(fs.openPath("/sparse.bin", kOpenDirectory, 0U, rootIno), victorios::abi::kErrNotDir);
    const uint8_t tailByte = 0x5AU;
    ASSERT_EQ(fs.writeInode(fIno, 2050ULL, victorios::types::Span<const uint8_t>(&tailByte, 1U)), 1LL);
    uint8_t holeBuf[2060] {};
    ASSERT_EQ(fs.readInode(fIno, 0ULL, victorios::types::Span<uint8_t>(holeBuf, sizeof(holeBuf))), 2051LL);
    EXPECT_EQ(holeBuf[0], 0U);
    EXPECT_EQ(holeBuf[1024], 0U);
    EXPECT_EQ(holeBuf[2050], 0x5AU);

    // Truncate flag on existing writable file resets size to 0.
    uint32_t truncIno = 0U;
    ASSERT_EQ(fs.openPath("/sparse.bin", kOpenWriteOnly | kOpenTrunc, 0U, truncIno), 0LL);
    VfsStat st {};
    ASSERT_EQ(fs.stat("/sparse.bin", st), 0LL);
    EXPECT_EQ(st.sizeBytes, 0ULL);

    // Invalid operations on non-directories, directories, and duplicates.
    EXPECT_EQ(
        fs.openPath("/sparse.bin/child", kOpenCreate | kOpenReadWrite, 0644U, rootIno), victorios::abi::kErrNotDir);
    EXPECT_EQ(fs.mkdir("/sparse.bin"), victorios::abi::kErrExist);
    EXPECT_EQ(fs.rmdir("/sparse.bin"), victorios::abi::kErrNotDir);
    EXPECT_EQ(fs.rmdir("/missing_dir"), victorios::abi::kErrNoEnt);
    EXPECT_EQ(fs.unlink("/missing_file"), victorios::abi::kErrNoEnt);
    char nm[32] {};
    EXPECT_EQ(fs.readDir(fIno, 0U, nm, sizeof(nm), st), victorios::abi::kErrNotDir);
    EXPECT_EQ(
        fs.readInode(kExt2RootInode, 0ULL, victorios::types::Span<uint8_t>(holeBuf, 4U)), victorios::abi::kErrIsDir);
    EXPECT_EQ(fs.writeInode(kExt2RootInode, 0ULL, victorios::types::Span<const uint8_t>(&tailByte, 1U)),
        victorios::abi::kErrIsDir);
    EXPECT_EQ(fs.truncateInode(kExt2RootInode, 0ULL), victorios::abi::kErrIsDir);
    EXPECT_EQ(fs.readlink("/sparse.bin", nm, sizeof(nm)), victorios::abi::kErrInvalidArg);
    EXPECT_EQ(fs.link("/", "/root_hard"), victorios::abi::kErrPerm);
    EXPECT_EQ(fs.link("/sparse.bin", "/sparse.bin"), victorios::abi::kErrExist);
    EXPECT_EQ(fs.symlink("/target", "/sparse.bin"), victorios::abi::kErrExist);
    EXPECT_EQ(fs.symlink("", "/empty_sym"), victorios::abi::kErrInvalidArg);

    // Overwrite file and empty directory via rename, plus error mismatch checks.
    uint32_t f2 = 0U;
    ASSERT_EQ(fs.openPath("/other.bin", kOpenCreate | kOpenReadWrite, 0644U, f2), 0LL);
    ASSERT_EQ(fs.mkdir("/emptydir"), 0LL);
    EXPECT_EQ(fs.rename("/sparse.bin", "/emptydir"), victorios::abi::kErrIsDir);
    EXPECT_EQ(fs.rename("/emptydir", "/sparse.bin"), victorios::abi::kErrNotDir);
    ASSERT_EQ(fs.rename("/other.bin", "/sparse.bin"), 0LL);
    ASSERT_EQ(fs.mkdir("/d2"), 0LL);
    ASSERT_EQ(fs.rename("/emptydir", "/d2"), 0LL);
    EXPECT_EQ(fs.rename("/d2", "/d2"), 0LL);

    // Force directory expansion beyond one 1024-byte block (many long names in /d2).
    for (int i = 0; i < 40; ++i) {
        char path[64] {};
        std::snprintf(path, sizeof(path), "/d2/long_directory_entry_name_%02d", i);
        uint32_t ci = 0U;
        ASSERT_EQ(fs.openPath(path, kOpenCreate | kOpenWriteOnly, 0644U, ci), 0LL);
    }
    size_t childCount = 0U;
    while (fs.readDir(3U /* any */, childCount, nm, sizeof(nm), st) >= 0LL)
        break;
    ASSERT_EQ(fs.stat("/d2", st), 0LL);
    EXPECT_GE(st.sizeBytes, 2048ULL);
    size_t d2Idx = 0U;
    VfsStat entryStat {};
    for (;;) {
        const int64_t rc = fs.readDir(st.inode, d2Idx, nm, sizeof(nm), entryStat);
        if (rc == 0LL)
            break;
        ASSERT_EQ(rc, 28LL);
        EXPECT_EQ(static_cast<size_t>(rc), std::strlen(nm));
        ++d2Idx;
    }
    EXPECT_EQ(d2Idx, 40U);
}

TEST(Ext2FsTest, PersistsOwnershipAndTimestampsAcrossUnmountAndMount)
{
    MockBlockDevice dev = makeFormattedExt2(256U, 64U);
    Ext2Fs<MockBlockDevice> fs;
    ASSERT_TRUE(fs.mount(dev));

    uint32_t fileIno = 0U;
    ASSERT_EQ(fs.openPath("/meta.dat", kOpenCreate | kOpenReadWrite, 0644U, fileIno), 0LL);
    ASSERT_EQ(fs.symlink("/meta.dat", "/meta.lnk"), 0LL);

    // Partial chown, full chown, and symlink no-follow.
    ASSERT_EQ(fs.chown("/meta.dat", 1000U, 0xFFFFFFFFU), 0LL);
    ASSERT_EQ(fs.chownInode(fileIno, 0xFFFFFFFFU, 1001U), 0LL);
    ASSERT_EQ(fs.chown("/meta.lnk", 77U, 88U, false), 0LL);

    // Timestamp updates: both, atime-only, symlink no-follow, omit-both.
    ASSERT_EQ(fs.utimens("/meta.dat",
                  victorios::fs::UtimensSpec { .atimeSec = 1700000100LL,
                      .updateAtime                       = true,
                      .mtimeSec                          = 1700000200LL,
                      .updateMtime                       = true,
                      .ctimeSec                          = 1700000300LL }),
        0LL);
    ASSERT_EQ(
        fs.utimensInode(fileIno,
            victorios::fs::UtimensSpec { .atimeSec = 1700000400LL, .updateAtime = true, .ctimeSec = 1700000500LL }),
        0LL);
    ASSERT_EQ(
        fs.utimens("/meta.lnk",
            victorios::fs::UtimensSpec { .mtimeSec = 1700000600LL, .updateMtime = true, .ctimeSec = 1700000700LL },
            false),
        0LL);
    ASSERT_EQ(fs.utimensInode(
                  fileIno, victorios::fs::UtimensSpec { .atimeSec = 1LL, .mtimeSec = 2LL, .ctimeSec = 1700000999LL }),
        0LL);

    ASSERT_TRUE(fs.sync());
    fs.unmount();

    // Remount and verify persisted on-disk inode metadata.
    ASSERT_TRUE(fs.mount(dev));
    VfsStat st {};
    ASSERT_EQ(fs.stat("/meta.dat", st), 0LL);
    EXPECT_EQ(st.uid, 1000U);
    EXPECT_EQ(st.gid, 1001U);
    EXPECT_EQ(st.atimeSec, 1700000400LL);
    EXPECT_EQ(st.mtimeSec, 1700000200LL);
    EXPECT_EQ(st.ctimeSec, 1700000500LL);

    VfsStat lst {};
    ASSERT_EQ(fs.lstat("/meta.lnk", lst), 0LL);
    EXPECT_EQ(lst.uid, 77U);
    EXPECT_EQ(lst.gid, 88U);
    EXPECT_EQ(lst.atimeSec, 0LL);
    EXPECT_EQ(lst.mtimeSec, 1700000600LL);
    EXPECT_EQ(lst.ctimeSec, 1700000700LL);

    // Error paths including unmounted device.
    const victorios::fs::UtimensSpec errSpec {
        .atimeSec = 1LL, .updateAtime = true, .mtimeSec = 1LL, .updateMtime = true, .ctimeSec = 1LL
    };
    EXPECT_EQ(fs.chown("/missing", 1U, 1U), victorios::abi::kErrNoEnt);
    EXPECT_EQ(fs.chownInode(0U, 1U, 1U), victorios::abi::kErrBadCap);
    EXPECT_EQ(fs.utimens("/missing", errSpec), victorios::abi::kErrNoEnt);
    EXPECT_EQ(fs.utimensInode(0U, errSpec), victorios::abi::kErrBadCap);

    fs.unmount();
    EXPECT_EQ(fs.chownInode(fileIno, 1U, 1U), victorios::abi::kErrIo);
    EXPECT_EQ(fs.utimensInode(fileIno, errSpec), victorios::abi::kErrIo);
}

TEST(Ext2FsTest, RejectsBadInodeSizeDanglingSymlinkCreateAndOffsetWraparound)
{
    // Non-power-of-two s_inode_size must fail mount().
    MockBlockDevice badDev = makeFormattedExt2(256U, 64U);
    put16(badDev.raw().data() + 1024U, 0x58U, 130U);
    Ext2Fs<MockBlockDevice> badFs;
    EXPECT_FALSE(badFs.mount(badDev));

    MockBlockDevice dev = makeFormattedExt2(256U, 64U);
    Ext2Fs<MockBlockDevice> fs;
    ASSERT_TRUE(fs.mount(dev));

    ASSERT_EQ(fs.symlink("/nonexistent-target", "/dangling"), 0LL);
    uint32_t symIno = 0U;
    ASSERT_EQ(fs.openPath("/dangling", kOpenCreate | kOpenReadWrite, 0644U, symIno), victorios::abi::kErrNoEnt);
    EXPECT_EQ(
        fs.openPath("/dangling", kOpenCreate | kOpenExcl | kOpenReadWrite, 0644U, symIno), victorios::abi::kErrExist);

    // Locate symlink inode directly and ensure raw read/write/truncate reject it.
    VfsStat symSt {};
    ASSERT_EQ(fs.lstat("/dangling", symSt), 0LL);
    uint8_t byte = 0x41U;
    EXPECT_EQ(
        fs.readInode(symSt.inode, 0ULL, victorios::types::Span<uint8_t>(&byte, 1U)), victorios::abi::kErrInvalidArg);
    EXPECT_EQ(fs.writeInode(symSt.inode, 0ULL, victorios::types::Span<const uint8_t>(&byte, 1U)),
        victorios::abi::kErrInvalidArg);
    EXPECT_EQ(fs.truncateInode(symSt.inode, 0ULL), victorios::abi::kErrInvalidArg);

    // Offset wraparound must fail with kErrNoSpc.
    uint32_t regIno = 0U;
    ASSERT_EQ(fs.openPath("/wrap.bin", kOpenCreate | kOpenReadWrite, 0644U, regIno), 0LL);
    EXPECT_EQ(fs.writeInode(regIno, 0xFFFFFFFFFFFFFFFEULL, victorios::types::Span<const uint8_t>(&byte, 4U)),
        victorios::abi::kErrNoSpc);
    EXPECT_EQ(fs.truncateInode(regIno, 0x100000000ULL), victorios::abi::kErrNoSpc);
}

TEST(Ext2FsTest, DefersUnlinkUntilReleaseAndEnforcesDacAndSetuidClearing)
{
    MockBlockDevice dev = makeFormattedExt2(256U, 64U);
    Ext2Fs<MockBlockDevice> fs;
    ASSERT_TRUE(fs.mount(dev));

    // Deferred unlink preserves open file data until releaseInode drops refs to zero.
    uint32_t ino = 0U;
    ASSERT_EQ(fs.openPath("/open.bin", kOpenCreate | kOpenReadWrite, 0644U, ino), 0LL);
    const uint8_t msg[] = "keep-alive";
    ASSERT_EQ(fs.writeInode(ino, 0ULL, victorios::types::Span<const uint8_t>(msg, 10U)), 10LL);
    ASSERT_TRUE(fs.retainInode(ino));
    ASSERT_EQ(fs.unlink("/open.bin"), 0LL);
    VfsStat st {};
    EXPECT_EQ(fs.stat("/open.bin", st), victorios::abi::kErrNoEnt);

    uint8_t readBack[16] {};
    ASSERT_EQ(fs.readInode(ino, 0ULL, victorios::types::Span<uint8_t>(readBack, sizeof(readBack))), 10LL);
    EXPECT_EQ(std::memcmp(readBack, msg, 10U), 0);

    Ext2StatFs before {};
    ASSERT_EQ(fs.statFs(before), 0LL);
    fs.releaseInode(ino);
    Ext2StatFs after {};
    ASSERT_EQ(fs.statFs(after), 0LL);
    EXPECT_EQ(after.freeInodes, before.freeInodes + 1ULL);
    EXPECT_EQ(after.freeBlocks, before.freeBlocks + 1ULL);

    // Non-root DAC: ownership on create, +x traversal check, and setuid clearing.
    victorios::sys::ProcessCredentials user {};
    user.uid  = 1000U;
    user.euid = 1000U;
    user.suid = 1000U;
    user.gid  = 1000U;
    user.egid = 1000U;
    user.sgid = 1000U;

    ASSERT_EQ(fs.mkdir("/priv"), 0LL);
    ASSERT_EQ(fs.chmod("/priv", 0700U), 0LL);
    EXPECT_EQ(fs.stat("/priv/hidden", st, user), victorios::abi::kErrPermission);

    ASSERT_EQ(fs.mkdir("/pub"), 0LL);
    ASSERT_EQ(fs.chmod("/pub", 0777U), 0LL);
    uint32_t uIno = 0U;
    ASSERT_EQ(fs.openPath("/pub/u.bin", kOpenCreate | kOpenReadWrite, 06755U, uIno, user), 0LL);
    ASSERT_EQ(fs.stat("/pub/u.bin", st, user), 0LL);
    EXPECT_EQ(st.uid, 1000U);
    EXPECT_EQ(st.gid, 1000U);
    EXPECT_EQ(st.mode & 06000U, 0U);

    // Root sets setuid/setgid; non-root write, truncate, chmod, and root chown clear them.
    ASSERT_EQ(fs.chmod("/pub/u.bin", 06755U), 0LL);
    ASSERT_EQ(fs.writeInode(uIno, 0ULL, victorios::types::Span<const uint8_t>(msg, 4U), user), 4LL);
    ASSERT_EQ(fs.stat("/pub/u.bin", st), 0LL);
    EXPECT_EQ(st.mode & 06000U, 0U);

    ASSERT_EQ(fs.chmod("/pub/u.bin", 06755U), 0LL);
    ASSERT_EQ(fs.truncateInode(uIno, 2ULL, user), 0LL);
    ASSERT_EQ(fs.stat("/pub/u.bin", st), 0LL);
    EXPECT_EQ(st.mode & 06000U, 0U);

    ASSERT_EQ(fs.chmod("/pub/u.bin", 06755U), 0LL);
    ASSERT_EQ(fs.chmod("/pub/u.bin", 06755U, user), 0LL);
    ASSERT_EQ(fs.stat("/pub/u.bin", st), 0LL);
    EXPECT_EQ(st.mode & 06000U, 0U);

    ASSERT_EQ(fs.chmod("/pub/u.bin", 06755U), 0LL);
    ASSERT_EQ(fs.chown("/pub/u.bin", 1000U, 1000U), 0LL);
    ASSERT_EQ(fs.stat("/pub/u.bin", st), 0LL);
    EXPECT_EQ(st.mode & 06000U, 0U);

    // Directory rename into its own descendant fails with EINVAL.
    ASSERT_EQ(fs.mkdir("/pub/tree"), 0LL);
    ASSERT_EQ(fs.mkdir("/pub/tree/child"), 0LL);
    EXPECT_EQ(fs.rename("/pub/tree", "/pub/tree/child/cycle"), victorios::abi::kErrInvalidArg);

    // Chroot confinement on Ext2Fs keeps absolute and relative symlinks inside /jail.
    ASSERT_EQ(fs.mkdir("/jail"), 0LL);
    ASSERT_EQ(fs.mkdir("/jail/sub"), 0LL);
    uint32_t jIno = 0U;
    ASSERT_EQ(fs.openPath("/jail/inside.txt", kOpenCreate | kOpenReadWrite, 0644U, jIno), 0LL);
    ASSERT_EQ(fs.writeInode(jIno, 0ULL, victorios::types::Span<const uint8_t>(msg, 4U)), 4LL);
    uint32_t rootSecret = 0U;
    ASSERT_EQ(fs.openPath("/outside.txt", kOpenCreate | kOpenReadWrite, 0644U, rootSecret), 0LL);
    ASSERT_EQ(fs.symlink("/inside.txt", "/jail/abs_in"), 0LL);
    ASSERT_EQ(fs.symlink("/outside.txt", "/jail/abs_esc"), 0LL);
    ASSERT_EQ(fs.symlink("../../../outside.txt", "/jail/sub/rel_esc"), 0LL);

    fs.setChrootDir("/jail");
    EXPECT_EQ(fs.stat("/jail/abs_in", st), 0LL);
    EXPECT_EQ(st.sizeBytes, 4U);
    EXPECT_EQ(fs.stat("/jail/abs_esc", st), victorios::abi::kErrNoEnt);
    EXPECT_EQ(fs.stat("/jail/sub/rel_esc", st), victorios::abi::kErrNoEnt);
    EXPECT_EQ(fs.stat("/outside.txt", st), victorios::abi::kErrNoEnt);
    fs.setChrootDir("/");
    EXPECT_EQ(fs.stat("/outside.txt", st), 0LL);
}

TEST(Ext2FsTest, CachedBlockDeviceBuffersWritesHandlesEvictionAndFlushes)
{
    struct CountingBlockDevice {
        MockBlockDevice inner;
        uint32_t reads { 0U };
        uint32_t writes { 0U };
        bool failWrites { false };
        bool failReads { false };

        explicit CountingBlockDevice(size_t sectors)
            : inner(sectors)
        {
        }

        bool readSectors(uint64_t lba, uint32_t count, victorios::types::Span<uint8_t> dst) noexcept
        {
            if (failReads)
                return false;
            ++reads;
            return inner.readSectors(lba, count, dst);
        }

        bool writeSectors(uint64_t lba, uint32_t count, victorios::types::Span<const uint8_t> src) noexcept
        {
            if (failWrites)
                return false;
            ++writes;
            return inner.writeSectors(lba, count, src);
        }

        bool flush() noexcept
        {
            return inner.flush();
        }
        uint64_t sectorCount() const noexcept
        {
            return inner.sectorCount();
        }
        bool isInitialized() const noexcept
        {
            return inner.isInitialized();
        }
    };

    static_assert(BlockDevice<CachedBlockDevice<CountingBlockDevice, 4U>>);

    CachedBlockDevice<CountingBlockDevice, 4U> cache;
    std::vector<uint8_t> buf(512U, 0x11U);
    EXPECT_FALSE(cache.isInitialized());
    EXPECT_EQ(cache.sectorCount(), 0ULL);
    EXPECT_FALSE(cache.readSectors(0ULL, 1U, buf));
    EXPECT_FALSE(cache.writeSectors(0ULL, 1U, buf));
    EXPECT_FALSE(cache.flush());

    CountingBlockDevice raw(16U);
    cache.attach(raw);
    EXPECT_TRUE(cache.isInitialized());
    EXPECT_EQ(cache.sectorCount(), 16ULL);
    EXPECT_TRUE(cache.readSectors(0ULL, 0U, buf));
    EXPECT_TRUE(cache.writeSectors(0ULL, 0U, buf));

    // Reject undersized spans and LBA overflow.
    EXPECT_FALSE(cache.readSectors(0ULL, 1U, victorios::types::Span<uint8_t>(buf.data(), 100U)));
    EXPECT_FALSE(cache.writeSectors(0ULL, 1U, victorios::types::Span<const uint8_t>(buf.data(), 100U)));
    EXPECT_FALSE(cache.readSectors(UINT64_MAX, 1U, buf));
    EXPECT_FALSE(cache.writeSectors(UINT64_MAX, 1U, buf));

    // Read miss loads once; second read hits cache with zero extra backing reads.
    raw.inner.raw()[0] = 0x5AU;
    ASSERT_TRUE(cache.readSectors(0ULL, 1U, buf));
    EXPECT_EQ(buf[0], 0x5AU);
    EXPECT_EQ(raw.reads, 1U);
    buf[0] = 0U;
    ASSERT_TRUE(cache.readSectors(0ULL, 1U, buf));
    EXPECT_EQ(buf[0], 0x5AU);
    EXPECT_EQ(raw.reads, 1U);

    // Buffered write stays dirty in cache and serves read-back without backing I/O.
    std::fill(buf.begin(), buf.end(), 0x7CU);
    ASSERT_TRUE(cache.writeSectors(0ULL, 1U, buf));
    EXPECT_EQ(raw.writes, 0U);
    std::vector<uint8_t> readBack(512U, 0U);
    ASSERT_TRUE(cache.readSectors(0ULL, 1U, readBack));
    EXPECT_EQ(readBack[0], 0x7CU);
    EXPECT_EQ(raw.reads, 1U);

    // Conflicting LBA 4 evicts dirty LBA 0 and writes it back to the backing store.
    std::fill(buf.begin(), buf.end(), 0x33U);
    ASSERT_TRUE(cache.writeSectors(4ULL, 1U, buf));
    EXPECT_EQ(raw.writes, 1U);
    EXPECT_EQ(raw.inner.raw()[0], 0x7CU);

    // Eviction write-back failure fails closed and preserves dirty state.
    raw.failWrites = true;
    EXPECT_FALSE(cache.readSectors(0ULL, 1U, readBack));
    EXPECT_FALSE(cache.writeSectors(0ULL, 1U, buf));
    EXPECT_FALSE(cache.flush());
    raw.failWrites = false;

    // Backing read failure marks slot invalid cleanly.
    raw.failReads = true;
    EXPECT_FALSE(cache.readSectors(5ULL, 1U, readBack));
    raw.failReads = false;

    // Explicit flush writes back dirty LBA 4 and flushes backing device.
    ASSERT_TRUE(cache.flush());
    EXPECT_EQ(raw.writes, 2U);
    EXPECT_EQ(raw.inner.raw()[4U * 512U], 0x33U);
    EXPECT_EQ(raw.inner.flushCount(), 1U);

    // End-to-end mount and read/write on Ext2Fs<CachedBlockDevice<...>>.
    MockBlockDevice ext2Raw = makeFormattedExt2();
    CachedBlockDevice<MockBlockDevice, 64U> ext2Cache;
    ext2Cache.attach(ext2Raw);
    Ext2Fs<CachedBlockDevice<MockBlockDevice, 64U>> fs;
    ASSERT_TRUE(fs.mount(ext2Cache));
    uint32_t ino = 0U;
    ASSERT_EQ(fs.openPath("/cached.txt", kOpenCreate | kOpenReadWrite, 0644U, ino), 0LL);
    const uint8_t payload[] = "hello cached ext2";
    ASSERT_EQ(fs.writeInode(ino, 0ULL, victorios::types::Span<const uint8_t>(payload, sizeof(payload))),
        static_cast<int64_t>(sizeof(payload)));
    uint8_t rx[sizeof(payload)] {};
    ASSERT_EQ(fs.readInode(ino, 0ULL, rx), static_cast<int64_t>(sizeof(rx)));
    EXPECT_EQ(std::memcmp(rx, payload, sizeof(payload)), 0);
    ASSERT_TRUE(fs.sync());

    // Multi-sector cold read-ahead loads 8 contiguous sectors in a single backing read.
    CountingBlockDevice raRaw(16U);
    for (uint32_t s = 0U; s < 16U; ++s)
        raRaw.inner.raw()[s * 512U] = static_cast<uint8_t>(0x10U + s);
    CachedBlockDevice<CountingBlockDevice, 32U> raCache;
    raCache.attach(raRaw);
    std::vector<uint8_t> sec(512U, 0U);
    ASSERT_TRUE(raCache.readSectors(0ULL, 1U, sec));
    EXPECT_EQ(sec[0], 0x10U);
    EXPECT_EQ(raRaw.reads, 1U);
    for (uint32_t s = 1U; s < 8U; ++s) {
        ASSERT_TRUE(raCache.readSectors(s, 1U, sec));
        EXPECT_EQ(sec[0], static_cast<uint8_t>(0x10U + s));
    }
    EXPECT_EQ(raRaw.reads, 1U);
}

TEST(Ext2FsTest, PreservesFull32BitUidAndGidAcrossOnDiskRoundTrip)
{
    MockBlockDevice raw = makeFormattedExt2();
    Ext2Fs<MockBlockDevice> fs;
    ASSERT_TRUE(fs.mount(raw));

    victorios::sys::ProcessCredentials highCreds {};
    highCreds.uid  = 65536U;
    highCreds.euid = 65536U;
    highCreds.suid = 65536U;
    highCreds.gid  = 65537U;
    highCreds.egid = 65537U;
    highCreds.sgid = 65537U;

    ASSERT_EQ(fs.mkdir("/pub", victorios::sys::kRootCreds), 0LL);
    ASSERT_EQ(fs.chmod("/pub", 0777U, victorios::sys::kRootCreds), 0LL);
    uint32_t ino = 0U;
    ASSERT_EQ(fs.openPath("/pub/highuid.txt", kOpenCreate | kOpenReadWrite, 0644U, ino, highCreds), 0LL);
    VfsStat st {};
    ASSERT_EQ(fs.statInode(ino, st), 0LL);
    EXPECT_EQ(st.uid, 65536U);
    EXPECT_EQ(st.gid, 65537U);
    EXPECT_NE(st.uid, 0U);

    // Chown to another >16-bit UID/GID must persist identically without truncating to root (0).
    ASSERT_EQ(fs.chown("/pub/highuid.txt", 0x00020000U, 0x00030005U, true, victorios::sys::kRootCreds), 0LL);
    ASSERT_EQ(fs.statInode(ino, st), 0LL);
    EXPECT_EQ(st.uid, 0x00020000U);
    EXPECT_EQ(st.gid, 0x00030005U);
}
