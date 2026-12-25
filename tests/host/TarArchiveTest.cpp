#include "victorios/fs/TarArchive.hpp"

#include <cstring>
#include <gtest/gtest.h>
#include <string>
#include <vector>

using victorios::fs::kTarBlockSize;
using victorios::fs::TarArchive;
using victorios::fs::TarEntryView;
using victorios::fs::TarHeader;

namespace {

void writeOctal(char* dst, size_t width, uint64_t value)
{
    std::memset(dst, '0', width - 1U);
    dst[width - 1U] = '\0';
    for (size_t i = width - 1U; i > 0U; --i) {
        dst[i - 1U] = static_cast<char>('0' + (value & 7ULL));
        value >>= 3U;
    }
}

void appendTarEntry(std::vector<uint8_t>& archive, const char* name, char typeflag, const std::string& content)
{
    TarHeader hdr { };
    std::memset(&hdr, 0, sizeof(hdr));
    std::strncpy(hdr.name, name, sizeof(hdr.name) - 1U);
    writeOctal(hdr.mode, sizeof(hdr.mode), typeflag == '5' ? 0755ULL : 0644ULL);
    writeOctal(hdr.uid, sizeof(hdr.uid), 0ULL);
    writeOctal(hdr.gid, sizeof(hdr.gid), 0ULL);
    writeOctal(hdr.size, sizeof(hdr.size), content.size());
    writeOctal(hdr.mtime, sizeof(hdr.mtime), 0ULL);
    std::memset(hdr.chksum, ' ', sizeof(hdr.chksum));
    hdr.typeflag = typeflag;
    std::memcpy(hdr.magic, "ustar", 6U);
    hdr.version[0] = '0';
    hdr.version[1] = '0';

    const auto* raw = reinterpret_cast<const uint8_t*>(&hdr);
    uint64_t sum    = 0ULL;
    for (size_t i = 0U; i < kTarBlockSize; ++i)
        sum += raw[i];
    writeOctal(hdr.chksum, sizeof(hdr.chksum), sum);

    const size_t prev = archive.size();
    archive.resize(prev + kTarBlockSize, 0U);
    std::memcpy(archive.data() + prev, &hdr, sizeof(hdr));

    if (!content.empty()) {
        const size_t padded    = (content.size() + kTarBlockSize - 1U) & ~(kTarBlockSize - 1U);
        const size_t dataStart = archive.size();
        archive.resize(dataStart + padded, 0U);
        std::memcpy(archive.data() + dataStart, content.data(), content.size());
    }
}

} // namespace

TEST(TarArchiveTest, ParsesUstarEntriesAndFindsFilesByPath)
{
    std::vector<uint8_t> archive;
    appendTarEntry(archive, "etc/", '5', "");
    appendTarEntry(archive, "./etc/motd", '0', "Welcome to victorios M5\n");
    appendTarEntry(archive, "bin/readme.txt", '0', "ramdisk-ok");
    archive.resize(archive.size() + (2U * kTarBlockSize), 0U);

    size_t count = 0U;
    EXPECT_EQ(TarArchive::forEachEntry(archive, [&](const TarEntryView&) { ++count; }), 3U);
    EXPECT_EQ(count, 3U);

    TarEntryView found { };
    ASSERT_TRUE(TarArchive::findEntry(archive, "/etc/motd", found));
    EXPECT_FALSE(found.isDirectory);
    ASSERT_EQ(found.data.size(), 24U);
    EXPECT_EQ(
        std::string(reinterpret_cast<const char*>(found.data.data()), found.data.size()), "Welcome to victorios M5\n");

    ASSERT_TRUE(TarArchive::findEntry(archive, "etc/", found));
    EXPECT_TRUE(found.isDirectory);

    EXPECT_FALSE(TarArchive::findEntry(archive, "/missing/file", found));
    EXPECT_FALSE(TarArchive::findEntry(archive, "/", found));

    TarHeader symHdr { };
    std::memset(&symHdr, 0, sizeof(symHdr));
    std::strncpy(symHdr.name, "bin/sh", sizeof(symHdr.name) - 1U);
    std::strncpy(symHdr.linkname, "xcu", sizeof(symHdr.linkname) - 1U);
    writeOctal(symHdr.mode, sizeof(symHdr.mode), 0777ULL);
    writeOctal(symHdr.uid, sizeof(symHdr.uid), 0ULL);
    writeOctal(symHdr.gid, sizeof(symHdr.gid), 0ULL);
    writeOctal(symHdr.size, sizeof(symHdr.size), 0ULL);
    writeOctal(symHdr.mtime, sizeof(symHdr.mtime), 0ULL);
    std::memset(symHdr.chksum, ' ', sizeof(symHdr.chksum));
    symHdr.typeflag = '2';
    std::memcpy(symHdr.magic, "ustar", 6U);
    symHdr.version[0]  = '0';
    symHdr.version[1]  = '0';
    const auto* rawSym = reinterpret_cast<const uint8_t*>(&symHdr);
    uint64_t symSum    = 0ULL;
    for (size_t i = 0U; i < kTarBlockSize; ++i)
        symSum += rawSym[i];
    writeOctal(symHdr.chksum, sizeof(symHdr.chksum), symSum);
    std::vector<uint8_t> symArc(kTarBlockSize, 0U);
    std::memcpy(symArc.data(), &symHdr, kTarBlockSize);
    symArc.resize(3U * kTarBlockSize, 0U);
    ASSERT_TRUE(TarArchive::findEntry(symArc, "/bin/sh", found));
    EXPECT_TRUE(found.isSymlink);
    EXPECT_EQ(found.linkTarget.size(), 3U);
}

TEST(TarArchiveTest, RejectsInvalidOctalChecksumsAndTruncatedPayloads)
{
    uint64_t out = 0ULL;
    EXPECT_FALSE(TarArchive::parseOctal(nullptr, 8U, out));
    EXPECT_FALSE(TarArchive::parseOctal("   ", 3U, out));
    EXPECT_FALSE(TarArchive::parseOctal("089", 3U, out));
    EXPECT_TRUE(TarArchive::parseOctal("  00755 ", 8U, out));
    EXPECT_EQ(out, 0755ULL);

    EXPECT_FALSE(TarArchive::isZeroBlock(nullptr));
    std::vector<uint8_t> one(kTarBlockSize, 0U);
    EXPECT_TRUE(TarArchive::isZeroBlock(one.data()));
    one[10] = 1U;
    EXPECT_FALSE(TarArchive::isZeroBlock(one.data()));

    std::vector<uint8_t> badChecksum;
    appendTarEntry(badChecksum, "etc/motd", '0', "abc");
    badChecksum[10] ^= 0xFFU;
    EXPECT_EQ(TarArchive::forEachEntry(badChecksum, [](const TarEntryView&) { }), 0U);

    std::vector<uint8_t> badSize;
    appendTarEntry(badSize, "etc/motd", '0', "abc");
    // Corrupt checksum cleanly using invalid size octals via direct edit.
    TarHeader hdr { };
    std::memset(&hdr, 0, sizeof(hdr));
    std::memcpy(hdr.name, "bad", 4U);
    std::memcpy(hdr.size, "zzzzzzzzzzz", 12U);
    std::memset(hdr.chksum, ' ', sizeof(hdr.chksum));
    const auto* raw = reinterpret_cast<const uint8_t*>(&hdr);
    uint64_t sum    = 0ULL;
    for (size_t i = 0U; i < kTarBlockSize; ++i)
        sum += raw[i];
    writeOctal(hdr.chksum, sizeof(hdr.chksum), sum);
    std::vector<uint8_t> badSizeBuf(kTarBlockSize, 0U);
    std::memcpy(badSizeBuf.data(), &hdr, kTarBlockSize);
    EXPECT_EQ(TarArchive::forEachEntry(badSizeBuf, [](const TarEntryView&) { }), 0U);

    // Truncated payload beyond archive bounds stops parsing safely.
    std::vector<uint8_t> truncated;
    appendTarEntry(truncated, "big.bin", '0', std::string(1024U, 'x'));
    truncated.resize(kTarBlockSize + 100U);
    EXPECT_EQ(TarArchive::forEachEntry(truncated, [](const TarEntryView&) { }), 0U);
}
