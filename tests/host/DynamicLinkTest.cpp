#include "victorios/elf/DynamicSection.hpp"
#include "victorios/elf/RelocateOps.hpp"
#include "victorios/elf/SymbolHash.hpp"
#include "victorios/elf/TlsOps.hpp"

#include <algorithm>
#include <cstring>
#include <gtest/gtest.h>
#include <vector>

namespace {

using victorios::elf::DynamicError;
using victorios::elf::DynamicInfo;
using victorios::elf::DynamicSectionParser;
using victorios::elf::Elf64Header;
using victorios::elf::Elf64ProgramHeader;
using victorios::elf::gnuHash;
using victorios::elf::HashError;
using victorios::elf::kDynFiniArray;
using victorios::elf::kDynFiniArraySize;
using victorios::elf::kDynFlags;
using victorios::elf::kDynGnuHash;
using victorios::elf::kDynHash;
using victorios::elf::kDynInitArray;
using victorios::elf::kDynInitArraySize;
using victorios::elf::kDynNeeded;
using victorios::elf::kDynNull;
using victorios::elf::kDynPltRel;
using victorios::elf::kDynPltRelSize;
using victorios::elf::kDynRela;
using victorios::elf::kDynRelaEntrySize;
using victorios::elf::kDynRelaSize;
using victorios::elf::kDynStrTab;
using victorios::elf::kDynSymTab;
using victorios::elf::kElfMagic0;
using victorios::elf::kElfMagic1;
using victorios::elf::kElfMagic2;
using victorios::elf::kElfMagic3;
using victorios::elf::kProgramTypeLoad;
using victorios::elf::kProgramTypeTls;
using victorios::elf::kRelocAbsolute64;
using victorios::elf::kRelocGlobDat;
using victorios::elf::kRelocJumpSlot;
using victorios::elf::kRelocNone;
using victorios::elf::kRelocPc32;
using victorios::elf::kRelocPlt32;
using victorios::elf::kRelocRelative;
using victorios::elf::RelocateOps;
using victorios::elf::RelocError;
using victorios::elf::SymbolHash;
using victorios::elf::sysVHash;
using victorios::elf::TlsError;
using victorios::elf::TlsOps;
using victorios::elf::TlsSegmentInfo;
using victorios::types::StringView;

void appendU32(std::vector<uint8_t>& bytes, uint32_t value)
{
    for (size_t i = 0U; i < 4U; ++i)
        bytes.push_back(static_cast<uint8_t>(value >> (i * 8U)));
}

void appendU64(std::vector<uint8_t>& bytes, uint64_t value)
{
    for (size_t i = 0U; i < 8U; ++i)
        bytes.push_back(static_cast<uint8_t>(value >> (i * 8U)));
}

void appendDyn(std::vector<uint8_t>& bytes, int64_t tag, uint64_t value)
{
    appendU64(bytes, static_cast<uint64_t>(tag));
    appendU64(bytes, value);
}

void appendRela(std::vector<uint8_t>& bytes, uint64_t offset, uint32_t symbol, uint32_t type, int64_t addend)
{
    appendU64(bytes, offset);
    appendU64(bytes, (static_cast<uint64_t>(symbol) << 32) | type);
    appendU64(bytes, static_cast<uint64_t>(addend));
}

uint32_t readU32(const std::vector<uint8_t>& bytes, size_t offset)
{
    uint32_t value = 0U;
    for (size_t i = 0U; i < 4U; ++i)
        value |= static_cast<uint32_t>(bytes[offset + i]) << (i * 8U);
    return value;
}

uint64_t readU64(const std::vector<uint8_t>& bytes, size_t offset)
{
    uint64_t value = 0ULL;
    for (size_t i = 0U; i < 8U; ++i)
        value |= static_cast<uint64_t>(bytes[offset + i]) << (i * 8U);
    return value;
}

std::vector<uint8_t> makeStringTab()
{
    return { 0U, 'f', 'o', 'o', 0U, 'b', 'a', 'r', 0U, 'b', 'a', 'z', 0U };
}

std::vector<uint8_t> makeSymbolTab()
{
    std::vector<uint8_t> tab;
    const uint32_t nameOffsets[4] = { 0U, 1U, 5U, 9U };
    for (size_t i = 0U; i < 4U; ++i) {
        appendU32(tab, nameOffsets[i]);
        tab.push_back(0U);
        tab.push_back(0U);
        tab.push_back(0U);
        tab.push_back(0U);
        appendU64(tab, 0ULL);
        appendU64(tab, 0ULL);
    }
    return tab;
}

std::vector<uint8_t> makeSysVHashSection()
{
    std::vector<uint8_t> hash;
    appendU32(hash, 3U);
    appendU32(hash, 4U);
    for (const uint32_t bucket : { 2U, 0U, 3U })
        appendU32(hash, bucket);
    for (const uint32_t chain : { 0U, 0U, 1U, 0U })
        appendU32(hash, chain);
    return hash;
}

std::vector<uint8_t> makeGnuHashSection()
{
    std::vector<uint8_t> hash;
    appendU32(hash, 3U);
    appendU32(hash, 1U);
    appendU32(hash, 2U);
    appendU32(hash, 7U);
    appendU64(hash, 0x0400008000000202ULL);
    appendU64(hash, 0x6ULL);
    for (const uint32_t bucket : { 1U, 0U, 3U })
        appendU32(hash, bucket);
    for (const uint32_t chain : { 0x0B887388U, 0x0B8860BBU, 0x0B8860C3U })
        appendU32(hash, chain);
    return hash;
}

std::vector<uint8_t> makeDynamicSection()
{
    std::vector<uint8_t> dyn;
    appendDyn(dyn, kDynNeeded, 1U);
    appendDyn(dyn, kDynNeeded, 7U);
    appendDyn(dyn, kDynStrTab, 0x1000U);
    appendDyn(dyn, kDynSymTab, 0x2000U);
    appendDyn(dyn, kDynRela, 0x3000U);
    appendDyn(dyn, kDynRelaSize, 0x80U);
    appendDyn(dyn, kDynRelaEntrySize, 24U);
    appendDyn(dyn, kDynHash, 0x4000U);
    appendDyn(dyn, kDynGnuHash, 0x5000U);
    appendDyn(dyn, kDynPltRel, 0x6000U);
    appendDyn(dyn, kDynPltRelSize, 0x40U);
    appendDyn(dyn, kDynInitArray, 0x7000U);
    appendDyn(dyn, kDynFiniArray, 0x8000U);
    appendDyn(dyn, kDynInitArraySize, 0x10U);
    appendDyn(dyn, kDynFiniArraySize, 0x18U);
    appendDyn(dyn, kDynFlags, 8U);
    appendDyn(dyn, kDynNull, 0U);
    return dyn;
}

std::vector<uint8_t> makeTlsImage(bool withTls, uint64_t tlsAlign)
{
    std::vector<uint8_t> image(512U, 0U);
    Elf64Header header { };
    header.ident[0]  = kElfMagic0;
    header.ident[1]  = kElfMagic1;
    header.ident[2]  = kElfMagic2;
    header.ident[3]  = kElfMagic3;
    header.phoff     = sizeof(Elf64Header);
    header.ehsize    = sizeof(Elf64Header);
    header.phentsize = sizeof(Elf64ProgramHeader);
    header.phnum     = withTls ? 2U : 1U;
    std::memcpy(image.data(), &header, sizeof(header));

    Elf64ProgramHeader load { };
    load.type   = kProgramTypeLoad;
    load.flags  = 5U;
    load.offset = 256U;
    load.vaddr  = 0x400000U;
    load.paddr  = 0x400000U;
    load.filesz = 32U;
    load.memsz  = 32U;
    load.align  = 4096U;
    std::memcpy(image.data() + sizeof(Elf64Header), &load, sizeof(load));

    if (withTls) {
        Elf64ProgramHeader tls { };
        tls.type   = kProgramTypeTls;
        tls.flags  = 4U;
        tls.offset = 256U;
        tls.vaddr  = 0x7000U;
        tls.paddr  = 0x7000U;
        tls.filesz = 0x41U;
        tls.memsz  = 0x41U;
        tls.align  = tlsAlign;
        std::memcpy(image.data() + sizeof(Elf64Header) + sizeof(Elf64ProgramHeader), &tls, sizeof(tls));
    }
    return image;
}

TEST(DynamicSectionTest, ParsesFullSection)
{
    const std::vector<uint8_t> dyn = makeDynamicSection();
    DynamicInfo info { };
    EXPECT_EQ(DynamicSectionParser::parse(dyn, info), DynamicError::Ok);
    EXPECT_EQ(info.neededCount, 2U);
    EXPECT_EQ(info.strTab, 0x1000ULL);
    EXPECT_EQ(info.symTab, 0x2000ULL);
    EXPECT_EQ(info.relaTab, 0x3000ULL);
    EXPECT_EQ(info.relaSize, 0x80ULL);
    EXPECT_EQ(info.relaEntrySize, 24ULL);
    EXPECT_EQ(info.hashTab, 0x4000ULL);
    EXPECT_EQ(info.gnuHashTab, 0x5000ULL);
    EXPECT_EQ(info.pltRelTab, 0x6000ULL);
    EXPECT_EQ(info.pltRelSize, 0x40ULL);
    EXPECT_EQ(info.initArray, 0x7000ULL);
    EXPECT_EQ(info.finiArray, 0x8000ULL);
    EXPECT_EQ(info.initArraySize, 0x10ULL);
    EXPECT_EQ(info.finiArraySize, 0x18ULL);
    EXPECT_EQ(info.flags, 8ULL);
}

TEST(DynamicSectionTest, StopsAtNullTerminator)
{
    std::vector<uint8_t> dyn = makeDynamicSection();
    appendDyn(dyn, kDynStrTab, 0xDEADULL);
    DynamicInfo info { };
    EXPECT_EQ(DynamicSectionParser::parse(dyn, info), DynamicError::Ok);
    EXPECT_EQ(info.strTab, 0x1000ULL);
}

TEST(DynamicSectionTest, IgnoresUnknownTags)
{
    std::vector<uint8_t> dyn;
    appendDyn(dyn, 0x1234, 0x55U);
    appendDyn(dyn, kDynNull, 0U);
    DynamicInfo info { };
    EXPECT_EQ(DynamicSectionParser::parse(dyn, info), DynamicError::Ok);
    EXPECT_EQ(info.neededCount, 0U);
}

TEST(DynamicSectionTest, RejectsShortBuffer)
{
    const std::vector<uint8_t> empty;
    const std::vector<uint8_t> shortBytes(8U, 0U);
    DynamicInfo info { };
    EXPECT_EQ(DynamicSectionParser::parse(empty, info), DynamicError::BufferTooSmall);
    EXPECT_EQ(DynamicSectionParser::parse(shortBytes, info), DynamicError::BufferTooSmall);
}

TEST(DynamicSectionTest, RejectsMisalignedSpan)
{
    const std::vector<uint8_t> bytes(24U, 0U);
    DynamicInfo info { };
    EXPECT_EQ(DynamicSectionParser::parse(bytes, info), DynamicError::InvalidEntrySize);
}

TEST(DynamicSectionTest, RejectsMissingNullTerminator)
{
    std::vector<uint8_t> dyn;
    appendDyn(dyn, kDynStrTab, 0x1000U);
    DynamicInfo info { };
    EXPECT_EQ(DynamicSectionParser::parse(dyn, info), DynamicError::MissingNullTerminator);
}

TEST(DynamicSectionTest, RejectsBadRelaEntrySize)
{
    std::vector<uint8_t> dyn;
    appendDyn(dyn, kDynRelaEntrySize, 16U);
    appendDyn(dyn, kDynNull, 0U);
    DynamicInfo info { };
    EXPECT_EQ(DynamicSectionParser::parse(dyn, info), DynamicError::InvalidRelaEntrySize);
}

TEST(SymbolHashTest, HashValuesMatchReference)
{
    EXPECT_EQ(sysVHash(StringView("")), 0U);
    EXPECT_EQ(sysVHash(StringView("foo")), 27999U);
    EXPECT_EQ(sysVHash(StringView("bar")), 26754U);
    EXPECT_EQ(sysVHash(StringView("baz")), 26762U);
    EXPECT_EQ(sysVHash(StringView("printf")), 125371814U);
    EXPECT_EQ(sysVHash(StringView("missing")), 67805239U);
    EXPECT_EQ(gnuHash(StringView("")), 5381U);
    EXPECT_EQ(gnuHash(StringView("foo")), 193491849U);
    EXPECT_EQ(gnuHash(StringView("bar")), 193487034U);
    EXPECT_EQ(gnuHash(StringView("baz")), 193487042U);
    EXPECT_EQ(gnuHash(StringView("printf")), 359345080U);
    EXPECT_EQ(gnuHash(StringView("missing")), 3348825183U);
}

TEST(SymbolHashTest, SysVLookupFindsEachSymbol)
{
    const std::vector<uint8_t> hash   = makeSysVHashSection();
    const std::vector<uint8_t> strTab = makeStringTab();
    const std::vector<uint8_t> symTab = makeSymbolTab();
    uint32_t index                    = 0U;
    EXPECT_EQ(SymbolHash::sysVLookup(hash, strTab, symTab, StringView("foo"), index), HashError::Ok);
    EXPECT_EQ(index, 1U);
    EXPECT_EQ(SymbolHash::sysVLookup(hash, strTab, symTab, StringView("bar"), index), HashError::Ok);
    EXPECT_EQ(index, 2U);
    EXPECT_EQ(SymbolHash::sysVLookup(hash, strTab, symTab, StringView("baz"), index), HashError::Ok);
    EXPECT_EQ(index, 3U);
}

TEST(SymbolHashTest, SysVLookupReportsNotFound)
{
    const std::vector<uint8_t> hash   = makeSysVHashSection();
    const std::vector<uint8_t> strTab = makeStringTab();
    const std::vector<uint8_t> symTab = makeSymbolTab();
    uint32_t index                    = 0U;
    EXPECT_EQ(SymbolHash::sysVLookup(hash, strTab, symTab, StringView("missing"), index), HashError::NotFound);
}

TEST(SymbolHashTest, SysVLookupRejectsBadGeometry)
{
    const std::vector<uint8_t> strTab = makeStringTab();
    const std::vector<uint8_t> symTab = makeSymbolTab();
    uint32_t index                    = 0U;

    std::vector<uint8_t> shortHeader(4U, 0U);
    EXPECT_EQ(SymbolHash::sysVLookup(shortHeader, strTab, symTab, StringView("foo"), index), HashError::BufferTooSmall);

    std::vector<uint8_t> zeroBuckets;
    appendU32(zeroBuckets, 0U);
    appendU32(zeroBuckets, 4U);
    EXPECT_EQ(SymbolHash::sysVLookup(zeroBuckets, strTab, symTab, StringView("foo"), index), HashError::InvalidHeader);

    std::vector<uint8_t> truncated;
    appendU32(truncated, 3U);
    appendU32(truncated, 4U);
    appendU32(truncated, 2U);
    appendU32(truncated, 0U);
    EXPECT_EQ(SymbolHash::sysVLookup(truncated, strTab, symTab, StringView("foo"), index), HashError::BufferTooSmall);
}

TEST(SymbolHashTest, SysVLookupRejectsChainOutOfRange)
{
    std::vector<uint8_t> hash;
    appendU32(hash, 3U);
    appendU32(hash, 4U);
    for (const uint32_t bucket : { 2U, 0U, 3U })
        appendU32(hash, bucket);
    for (const uint32_t chain : { 0U, 0U, 7U, 0U })
        appendU32(hash, chain);
    const std::vector<uint8_t> strTab = makeStringTab();
    const std::vector<uint8_t> symTab = makeSymbolTab();
    uint32_t index                    = 0U;
    EXPECT_EQ(SymbolHash::sysVLookup(hash, strTab, symTab, StringView("foo"), index), HashError::InvalidIndex);
}

TEST(SymbolHashTest, SysVLookupRejectsSymbolOutsideTable)
{
    const std::vector<uint8_t> hash   = makeSysVHashSection();
    const std::vector<uint8_t> strTab = makeStringTab();
    const std::vector<uint8_t> symTab(24U, 0U);
    uint32_t index = 0U;
    EXPECT_EQ(SymbolHash::sysVLookup(hash, strTab, symTab, StringView("bar"), index), HashError::InvalidIndex);
}

TEST(SymbolHashTest, SysVLookupHandlesNameOffsetOutsideStringTab)
{
    std::vector<uint8_t> symTab       = makeSymbolTab();
    symTab[24U]                       = 100U;
    const std::vector<uint8_t> hash   = makeSysVHashSection();
    const std::vector<uint8_t> strTab = makeStringTab();
    uint32_t index                    = 0U;
    EXPECT_EQ(SymbolHash::sysVLookup(hash, strTab, symTab, StringView("foo"), index), HashError::NotFound);
}

TEST(SymbolHashTest, GnuLookupFindsEachSymbol)
{
    const std::vector<uint8_t> hash   = makeGnuHashSection();
    const std::vector<uint8_t> strTab = makeStringTab();
    const std::vector<uint8_t> symTab = makeSymbolTab();
    uint32_t index                    = 0U;
    EXPECT_EQ(SymbolHash::gnuLookup(hash, strTab, symTab, StringView("foo"), index), HashError::Ok);
    EXPECT_EQ(index, 1U);
    EXPECT_EQ(SymbolHash::gnuLookup(hash, strTab, symTab, StringView("bar"), index), HashError::Ok);
    EXPECT_EQ(index, 2U);
    EXPECT_EQ(SymbolHash::gnuLookup(hash, strTab, symTab, StringView("baz"), index), HashError::Ok);
    EXPECT_EQ(index, 3U);
}

TEST(SymbolHashTest, GnuLookupReportsNotFound)
{
    const std::vector<uint8_t> hash   = makeGnuHashSection();
    const std::vector<uint8_t> strTab = makeStringTab();
    const std::vector<uint8_t> symTab = makeSymbolTab();
    uint32_t index                    = 0U;
    EXPECT_EQ(SymbolHash::gnuLookup(hash, strTab, symTab, StringView("missing"), index), HashError::NotFound);
    EXPECT_EQ(SymbolHash::gnuLookup(hash, strTab, symTab, StringView("qux"), index), HashError::NotFound);
}

TEST(SymbolHashTest, GnuLookupRejectsBadGeometry)
{
    const std::vector<uint8_t> strTab = makeStringTab();
    const std::vector<uint8_t> symTab = makeSymbolTab();
    uint32_t index                    = 0U;

    std::vector<uint8_t> shortHeader(8U, 0U);
    EXPECT_EQ(SymbolHash::gnuLookup(shortHeader, strTab, symTab, StringView("foo"), index), HashError::BufferTooSmall);

    std::vector<uint8_t> zeroBuckets = makeGnuHashSection();
    zeroBuckets[0]                   = 0U;
    EXPECT_EQ(SymbolHash::gnuLookup(zeroBuckets, strTab, symTab, StringView("foo"), index), HashError::InvalidHeader);

    std::vector<uint8_t> badBloom = makeGnuHashSection();
    badBloom[8]                   = 3U;
    EXPECT_EQ(SymbolHash::gnuLookup(badBloom, strTab, symTab, StringView("foo"), index), HashError::InvalidHeader);

    std::vector<uint8_t> truncated;
    appendU32(truncated, 3U);
    appendU32(truncated, 1U);
    appendU32(truncated, 2U);
    appendU32(truncated, 7U);
    appendU64(truncated, 0x6ULL);
    EXPECT_EQ(SymbolHash::gnuLookup(truncated, strTab, symTab, StringView("foo"), index), HashError::BufferTooSmall);
}

TEST(SymbolHashTest, GnuLookupRejectsEmptyBucket)
{
    std::vector<uint8_t> hash         = makeGnuHashSection();
    hash[32]                          = 0U;
    const std::vector<uint8_t> strTab = makeStringTab();
    const std::vector<uint8_t> symTab = makeSymbolTab();
    uint32_t index                    = 0U;
    EXPECT_EQ(SymbolHash::gnuLookup(hash, strTab, symTab, StringView("foo"), index), HashError::NotFound);
}

TEST(SymbolHashTest, GnuLookupRejectsChainOverflow)
{
    std::vector<uint8_t> hash = makeGnuHashSection();
    hash.resize(hash.size() - 4U);
    const std::vector<uint8_t> strTab = makeStringTab();
    const std::vector<uint8_t> symTab = makeSymbolTab();
    uint32_t index                    = 0U;
    EXPECT_EQ(SymbolHash::gnuLookup(hash, strTab, symTab, StringView("baz"), index), HashError::InvalidIndex);
}

TEST(RelocateOpsTest, AppliesAbsoluteAndSymbolValues)
{
    std::vector<uint8_t> target(8U, 0U);
    EXPECT_EQ(RelocateOps::applyOne({ kRelocAbsolute64, 0x10, 0x1000U, 0U, 0U }, target), RelocError::Ok);
    EXPECT_EQ(readU64(target, 0U), 0x1010ULL);

    std::fill(target.begin(), target.end(), 0U);
    EXPECT_EQ(RelocateOps::applyOne({ kRelocGlobDat, 0x10, 0x1000U, 0U, 0U }, target), RelocError::Ok);
    EXPECT_EQ(readU64(target, 0U), 0x1000ULL);

    std::fill(target.begin(), target.end(), 0U);
    EXPECT_EQ(RelocateOps::applyOne({ kRelocJumpSlot, 0x20, 0x1000U, 0U, 0U }, target), RelocError::Ok);
    EXPECT_EQ(readU64(target, 0U), 0x1020ULL);
}

TEST(RelocateOpsTest, AppliesRelativeValue)
{
    std::vector<uint8_t> target(8U, 0U);
    EXPECT_EQ(RelocateOps::applyOne({ kRelocRelative, 0x100, 0U, 0x400000U, 0U }, target), RelocError::Ok);
    EXPECT_EQ(readU64(target, 0U), 0x400100ULL);
}

TEST(RelocateOpsTest, AppliesPcRelativeValues)
{
    std::vector<uint8_t> target(4U, 0U);
    EXPECT_EQ(RelocateOps::applyOne({ kRelocPc32, 0, 0x2000U, 0U, 0x1000U }, target), RelocError::Ok);
    EXPECT_EQ(readU32(target, 0U), 0x1000U);

    std::fill(target.begin(), target.end(), 0U);
    EXPECT_EQ(RelocateOps::applyOne({ kRelocPlt32, 0, 0x1000U, 0U, 0x2000U }, target), RelocError::Ok);
    EXPECT_EQ(readU32(target, 0U), 0xFFFFF000U);
}

TEST(RelocateOpsTest, RejectsPcRelativeOverflow)
{
    std::vector<uint8_t> target(4U, 0U);
    EXPECT_EQ(RelocateOps::applyOne({ kRelocPc32, 0, 0x100000000ULL, 0U, 0U }, target), RelocError::Overflow);
}

TEST(RelocateOpsTest, RejectsUnsupportedType)
{
    std::vector<uint8_t> target(8U, 0U);
    EXPECT_EQ(RelocateOps::applyOne({ 5U, 0, 0U, 0U, 0U }, target), RelocError::UnsupportedType);
}

TEST(RelocateOpsTest, RejectsSmallTargets)
{
    std::vector<uint8_t> small(4U, 0U);
    EXPECT_EQ(RelocateOps::applyOne({ kRelocAbsolute64, 0, 0U, 0U, 0U }, small), RelocError::TargetOutOfBounds);
    EXPECT_EQ(RelocateOps::applyOne({ kRelocJumpSlot, 0, 0U, 0U, 0U }, small), RelocError::TargetOutOfBounds);
    EXPECT_EQ(RelocateOps::applyOne({ kRelocGlobDat, 0, 0U, 0U, 0U }, small), RelocError::TargetOutOfBounds);
    EXPECT_EQ(RelocateOps::applyOne({ kRelocRelative, 0, 0U, 0U, 0U }, small), RelocError::TargetOutOfBounds);
    std::vector<uint8_t> tiny(2U, 0U);
    EXPECT_EQ(RelocateOps::applyOne({ kRelocPc32, 0, 0U, 0U, 0U }, tiny), RelocError::TargetOutOfBounds);
    EXPECT_EQ(RelocateOps::applyOne({ kRelocPlt32, 0, 0U, 0U, 0U }, tiny), RelocError::TargetOutOfBounds);
}

TEST(RelocateOpsTest, AcceptsNoneTypeWithEmptyTarget)
{
    std::vector<uint8_t> empty;
    EXPECT_EQ(RelocateOps::applyOne({ kRelocNone, 0, 0U, 0U, 0U }, empty), RelocError::Ok);
}

TEST(RelocateOpsTest, ApplyAllAppliesEveryEntry)
{
    std::vector<uint8_t> relas;
    appendRela(relas, 0U, 1U, kRelocAbsolute64, 4);
    appendRela(relas, 8U, 0U, kRelocRelative, 0x100);
    appendRela(relas, 16U, 2U, kRelocPc32, 0);
    std::vector<uint8_t> object(32U, 0U);
    size_t resolveCalls = 0U;
    const auto resolve  = [&resolveCalls](uint32_t symbol) -> uint64_t {
        ++resolveCalls;
        return symbol == 1U ? 0x500000ULL : 0x600000ULL;
    };
    EXPECT_EQ(RelocateOps::applyAll(relas, 0x400000ULL, 0x400000ULL, object, resolve), RelocError::Ok);
    EXPECT_EQ(resolveCalls, 2U);
    EXPECT_EQ(readU64(object, 0U), 0x500004ULL);
    EXPECT_EQ(readU64(object, 8U), 0x400100ULL);
    EXPECT_EQ(readU32(object, 16U), 0x1FFFF0U);
}

TEST(RelocateOpsTest, ApplyAllSkipsResolveForNoneAndRelative)
{
    std::vector<uint8_t> relas;
    appendRela(relas, 0U, 3U, kRelocNone, 0);
    appendRela(relas, 8U, 0U, kRelocRelative, 0x20);
    std::vector<uint8_t> object(32U, 0U);
    size_t resolveCalls = 0U;
    const auto resolve  = [&resolveCalls](uint32_t) -> uint64_t {
        ++resolveCalls;
        return 0x500000ULL;
    };
    EXPECT_EQ(RelocateOps::applyAll(relas, 0x400000ULL, 0x400000ULL, object, resolve), RelocError::Ok);
    EXPECT_EQ(resolveCalls, 0U);
    EXPECT_EQ(readU64(object, 8U), 0x400020ULL);
}

TEST(RelocateOpsTest, ApplyAllAcceptsEmptyArray)
{
    std::vector<uint8_t> relas;
    std::vector<uint8_t> object(32U, 0U);
    const auto resolve = [](uint32_t) -> uint64_t { return 0ULL; };
    EXPECT_EQ(RelocateOps::applyAll(relas, 0U, 0U, object, resolve), RelocError::Ok);
}

TEST(RelocateOpsTest, ApplyAllRejectsMisalignedArray)
{
    const std::vector<uint8_t> relas(25U, 0U);
    std::vector<uint8_t> object(32U, 0U);
    const auto resolve = [](uint32_t) -> uint64_t { return 0ULL; };
    EXPECT_EQ(RelocateOps::applyAll(relas, 0U, 0U, object, resolve), RelocError::RelaOutOfBounds);
}

TEST(RelocateOpsTest, ApplyAllStopsAtFirstError)
{
    std::vector<uint8_t> relas;
    appendRela(relas, 0U, 1U, kRelocAbsolute64, 4);
    appendRela(relas, 8U, 0U, 99U, 0);
    std::vector<uint8_t> object(32U, 0U);
    const auto resolve = [](uint32_t) -> uint64_t { return 0x500000ULL; };
    EXPECT_EQ(RelocateOps::applyAll(relas, 0U, 0U, object, resolve), RelocError::UnsupportedType);
    EXPECT_EQ(readU64(object, 0U), 0x500004ULL);
}

TEST(RelocateOpsTest, ApplyAllRejectsTargetOutOfBounds)
{
    std::vector<uint8_t> relas;
    appendRela(relas, 12U, 1U, kRelocAbsolute64, 0);
    std::vector<uint8_t> object(16U, 0U);
    const auto resolve = [](uint32_t) -> uint64_t { return 0x500000ULL; };
    EXPECT_EQ(RelocateOps::applyAll(relas, 0U, 0U, object, resolve), RelocError::TargetOutOfBounds);
}

TEST(TlsOpsTest, ParsesTlsSegment)
{
    const std::vector<uint8_t> image = makeTlsImage(true, 8U);
    TlsSegmentInfo info { };
    EXPECT_EQ(TlsOps::parseTlsSegment(image, info), TlsError::Ok);
    EXPECT_TRUE(info.present);
    EXPECT_EQ(info.vaddr, 0x7000ULL);
    EXPECT_EQ(info.memsz, 0x41ULL);
    EXPECT_EQ(info.align, 8ULL);
}

TEST(TlsOpsTest, ReportsAbsentSegment)
{
    const std::vector<uint8_t> image = makeTlsImage(false, 8U);
    TlsSegmentInfo info { };
    EXPECT_EQ(TlsOps::parseTlsSegment(image, info), TlsError::Ok);
    EXPECT_FALSE(info.present);
}

TEST(TlsOpsTest, ParsesTlsSegmentFromProgramHeaders)
{
    Elf64ProgramHeader phdrs[2] = { };
    phdrs[0].type               = kProgramTypeLoad;
    phdrs[1].type               = kProgramTypeTls;
    phdrs[1].vaddr              = 0x7000U;
    phdrs[1].filesz             = 0x41U;
    phdrs[1].memsz              = 0x82U;
    phdrs[1].align              = 8U;
    TlsSegmentInfo info { };
    const victorios::types::Span<const Elf64ProgramHeader> span(phdrs, 2U);
    EXPECT_EQ(TlsOps::parseTlsSegmentPhdrs(span, info), TlsError::Ok);
    EXPECT_TRUE(info.present);
    EXPECT_EQ(info.vaddr, 0x7000ULL);
    EXPECT_EQ(info.filesz, 0x41ULL);
    EXPECT_EQ(info.memsz, 0x82ULL);
    EXPECT_EQ(info.align, 8ULL);
}

TEST(TlsOpsTest, ProgramHeaderParseHandlesAbsentAndInvalid)
{
    Elf64ProgramHeader phdrs[1] = { };
    phdrs[0].type               = kProgramTypeLoad;
    TlsSegmentInfo info { };
    const victorios::types::Span<const Elf64ProgramHeader> span(phdrs, 1U);
    EXPECT_EQ(TlsOps::parseTlsSegmentPhdrs(span, info), TlsError::Ok);
    EXPECT_FALSE(info.present);

    phdrs[0].type  = kProgramTypeTls;
    phdrs[0].align = 3U;
    EXPECT_EQ(TlsOps::parseTlsSegmentPhdrs(span, info), TlsError::InvalidAlignment);

    const victorios::types::Span<const Elf64ProgramHeader> empty(phdrs, 0U);
    EXPECT_EQ(TlsOps::parseTlsSegmentPhdrs(empty, info), TlsError::Ok);
    EXPECT_FALSE(info.present);
}

TEST(TlsOpsTest, RejectsInvalidImages)
{
    TlsSegmentInfo info { };
    const std::vector<uint8_t> shortImage(32U, 0U);
    EXPECT_EQ(TlsOps::parseTlsSegment(shortImage, info), TlsError::BufferTooSmall);

    std::vector<uint8_t> badMagic = makeTlsImage(true, 8U);
    badMagic[0]                   = 0U;
    EXPECT_EQ(TlsOps::parseTlsSegment(badMagic, info), TlsError::InvalidMagic);

    std::vector<uint8_t> badEntrySize = makeTlsImage(true, 8U);
    badEntrySize[54]                  = 40U;
    EXPECT_EQ(TlsOps::parseTlsSegment(badEntrySize, info), TlsError::InvalidProgramTable);

    std::vector<uint8_t> badTableOffset = makeTlsImage(true, 8U);
    badTableOffset[33]                  = 0xFFU;
    EXPECT_EQ(TlsOps::parseTlsSegment(badTableOffset, info), TlsError::InvalidProgramTable);

    const std::vector<uint8_t> badAlign = makeTlsImage(true, 3U);
    EXPECT_EQ(TlsOps::parseTlsSegment(badAlign, info), TlsError::InvalidAlignment);
}

TEST(TlsOpsTest, AlignUpMath)
{
    EXPECT_EQ(TlsOps::alignUp(13U, 8U), 16ULL);
    EXPECT_EQ(TlsOps::alignUp(16U, 8U), 16ULL);
    EXPECT_EQ(TlsOps::alignUp(0U, 8U), 0ULL);
    EXPECT_EQ(TlsOps::alignUp(7U, 0U), 7ULL);
    EXPECT_EQ(TlsOps::alignUp(7U, 1U), 7ULL);
}

TEST(TlsOpsTest, AlignedModuleSizeMath)
{
    uint64_t size = 0ULL;
    const TlsSegmentInfo module { 0x7000ULL, 0x41ULL, 8ULL, true };
    EXPECT_EQ(TlsOps::alignedModuleSize(module, size), TlsError::Ok);
    EXPECT_EQ(size, 0x48ULL);

    const TlsSegmentInfo absent { 0ULL, 0ULL, 0ULL, false };
    EXPECT_EQ(TlsOps::alignedModuleSize(absent, size), TlsError::Ok);
    EXPECT_EQ(size, 0ULL);

    const TlsSegmentInfo empty { 0x7000ULL, 0ULL, 8ULL, true };
    EXPECT_EQ(TlsOps::alignedModuleSize(empty, size), TlsError::Ok);
    EXPECT_EQ(size, 0ULL);

    const TlsSegmentInfo badAlign { 0x7000ULL, 0x41ULL, 3ULL, true };
    EXPECT_EQ(TlsOps::alignedModuleSize(badAlign, size), TlsError::InvalidAlignment);

    const TlsSegmentInfo huge { 0x7000ULL, UINT64_MAX - 4ULL, 8ULL, true };
    EXPECT_EQ(TlsOps::alignedModuleSize(huge, size), TlsError::SizeOverflow);
}

TEST(TlsOpsTest, ComputeStaticBlockSizeMath)
{
    const TlsSegmentInfo modules[3] = {
        { 0x7000ULL, 0x41ULL, 8ULL, true },
        { 0x8000ULL, 0x10ULL, 8ULL, true },
        { 0ULL, 0ULL, 0ULL, false },
    };
    uint64_t total = 0ULL;
    EXPECT_EQ(TlsOps::computeStaticBlockSize(modules, total), TlsError::Ok);
    EXPECT_EQ(total, 0x58ULL);
}

TEST(TlsOpsTest, ComputeStaticBlockSizeRejectsOverflow)
{
    const TlsSegmentInfo modules[2] = {
        { 0x7000ULL, UINT64_MAX - 4ULL, 1ULL, true },
        { 0x8000ULL, 0x20ULL, 1ULL, true },
    };
    uint64_t total = 0ULL;
    EXPECT_EQ(TlsOps::computeStaticBlockSize(modules, total), TlsError::SizeOverflow);
}

TEST(TlsOpsTest, ComputeStaticBlockSizePropagatesErrors)
{
    const TlsSegmentInfo modules[1] = { { 0x7000ULL, 0x41ULL, 3ULL, true } };
    uint64_t total                  = 0ULL;
    EXPECT_EQ(TlsOps::computeStaticBlockSize(modules, total), TlsError::InvalidAlignment);
}

TEST(TlsOpsTest, DtvSizeAndModuleIds)
{
    EXPECT_EQ(TlsOps::dtvSize(0U), 16U);
    EXPECT_EQ(TlsOps::dtvSize(1U), 32U);
    EXPECT_EQ(TlsOps::dtvSize(4U), 80U);
    EXPECT_EQ(TlsOps::nextModuleId(1U), 2ULL);
    EXPECT_EQ(TlsOps::nextModuleId(5U), 6ULL);
    EXPECT_EQ(TlsOps::kMainModuleId, 1ULL);
}

TEST(TlsOpsTest, ComputeStaticLayoutAlignsModulesAndTotalSize)
{
    const TlsSegmentInfo modules[3] = {
        { 0x1000ULL, 12ULL, 64ULL, true, 12ULL },
        { 0ULL, 0ULL, 0ULL, false, 0ULL },
        { 0x2000ULL, 16ULL, 4096ULL, true, 8ULL },
    };
    victorios::elf::TlsStaticLayout layout { };
    EXPECT_EQ(TlsOps::computeStaticLayout(modules, layout), TlsError::Ok);
    EXPECT_EQ(layout.maxAlign, 4096ULL);
    EXPECT_EQ(layout.moduleOffsets[0], 64ULL);
    EXPECT_EQ(layout.moduleOffsets[1], 0ULL);
    EXPECT_EQ(layout.moduleOffsets[2], 4096ULL);
    EXPECT_EQ(layout.totalSize, 4096ULL);
}

TEST(TlsOpsTest, ComputeStaticLayoutRejectsInvalidInputs)
{
    victorios::elf::TlsStaticLayout layout { };
    const TlsSegmentInfo badAlign[1] = { { 0x1000ULL, 8ULL, 3ULL, true, 8ULL } };
    EXPECT_EQ(TlsOps::computeStaticLayout(badAlign, layout), TlsError::InvalidAlignment);

    const TlsSegmentInfo overflow[2] = {
        { 0x1000ULL, UINT64_MAX - 8ULL, 1ULL, true, 0ULL },
        { 0x2000ULL, 32ULL, 1ULL, true, 0ULL },
    };
    EXPECT_EQ(TlsOps::computeStaticLayout(overflow, layout), TlsError::SizeOverflow);

    const TlsSegmentInfo tooMany[17] { };
    EXPECT_EQ(TlsOps::computeStaticLayout(tooMany, layout), TlsError::SizeOverflow);
}

TEST(RelocateOpsTest, AppliesTlsRelocationsAndChecksBounds)
{
    using victorios::elf::kRelocAbsolute64;
    using victorios::elf::kRelocDtpMod64;
    using victorios::elf::kRelocDtpOff64;
    using victorios::elf::kRelocTpOff64;
    const auto readLe64 = [](const std::vector<uint8_t>& buf) -> uint64_t {
        uint64_t v = 0ULL;
        for (size_t i = 0U; i < 8U; ++i)
            v |= static_cast<uint64_t>(buf[i]) << (i * 8U);
        return v;
    };

    EXPECT_TRUE(RelocateOps::isTlsRelocation(kRelocDtpMod64));
    EXPECT_TRUE(RelocateOps::isTlsRelocation(kRelocDtpOff64));
    EXPECT_TRUE(RelocateOps::isTlsRelocation(kRelocTpOff64));
    EXPECT_FALSE(RelocateOps::isTlsRelocation(kRelocAbsolute64));

    std::vector<uint8_t> target(8U, 0U);
    EXPECT_EQ(RelocateOps::applyTlsOne({ kRelocDtpMod64, 0, 3ULL, 0x10ULL, -64LL }, target), RelocError::Ok);
    EXPECT_EQ(readLe64(target), 3ULL);

    EXPECT_EQ(RelocateOps::applyTlsOne({ kRelocDtpOff64, 4, 3ULL, 0x10ULL, -64LL }, target), RelocError::Ok);
    EXPECT_EQ(readLe64(target), 0x14ULL);

    EXPECT_EQ(RelocateOps::applyTlsOne({ kRelocTpOff64, 0, 1ULL, 0x10ULL, -64LL }, target), RelocError::Ok);
    EXPECT_EQ(readLe64(target), static_cast<uint64_t>(-48LL));

    EXPECT_EQ(RelocateOps::applyTlsOne({ 999U, 0, 1ULL, 0ULL, 0LL }, target), RelocError::UnsupportedType);

    std::vector<uint8_t> small(4U, 0U);
    EXPECT_EQ(RelocateOps::applyTlsOne({ kRelocDtpMod64, 0, 1ULL, 0ULL, 0LL }, small), RelocError::TargetOutOfBounds);
}

TEST(DynamicSectionTest, ParsesStrSizeAndTlsRejectsOverflowOrFileszAboveMemsz)
{
    std::vector<uint8_t> bytes;
    auto pushEntry = [&](int64_t tag, uint64_t val) {
        const victorios::elf::Elf64DynamicEntry e { tag, val };
        const auto* raw = reinterpret_cast<const uint8_t*>(&e);
        bytes.insert(bytes.end(), raw, raw + sizeof(e));
    };
    pushEntry(victorios::elf::kDynStrTab, 0x2000ULL);
    pushEntry(victorios::elf::kDynStrSize, 0x180ULL);
    pushEntry(victorios::elf::kDynNull, 0ULL);

    DynamicInfo info { };
    ASSERT_EQ(DynamicSectionParser::parse(bytes, info), DynamicError::Ok);
    EXPECT_EQ(info.strTab, 0x2000ULL);
    EXPECT_EQ(info.strSize, 0x180ULL);

    Elf64ProgramHeader bad { };
    bad.type   = victorios::elf::kProgramTypeTls;
    bad.vaddr  = 0x1000ULL;
    bad.filesz = 64ULL;
    bad.memsz  = 32ULL;
    bad.align  = 8ULL;
    TlsSegmentInfo tls { };
    EXPECT_EQ(TlsOps::parseTlsSegmentPhdrs(victorios::types::Span<const Elf64ProgramHeader>(&bad, 1U), tls),
        TlsError::SizeOverflow);
}

} // namespace
