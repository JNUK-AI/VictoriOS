#include "victorios/elf/Elf64.hpp"

#include <cstring>
#include <gtest/gtest.h>
#include <vector>

namespace {

using victorios::elf::Elf64Header;
using victorios::elf::Elf64Parser;
using victorios::elf::Elf64ProgramHeader;
using victorios::elf::kElfClass64;
using victorios::elf::kElfDataLittleEndian;
using victorios::elf::kElfMachineX86_64;
using victorios::elf::kElfMagic0;
using victorios::elf::kElfMagic1;
using victorios::elf::kElfMagic2;
using victorios::elf::kElfMagic3;
using victorios::elf::kProgramTypeLoad;
using victorios::elf::LoadSpan;
using victorios::elf::ParseError;

std::vector<uint8_t> makeSyntheticElf()
{
    std::vector<uint8_t> image(512U, 0U);

    Elf64Header hdr { };
    hdr.ident[0]  = kElfMagic0;
    hdr.ident[1]  = kElfMagic1;
    hdr.ident[2]  = kElfMagic2;
    hdr.ident[3]  = kElfMagic3;
    hdr.ident[4]  = kElfClass64;
    hdr.ident[5]  = kElfDataLittleEndian;
    hdr.ident[6]  = 1U;
    hdr.type      = 2U;
    hdr.machine   = kElfMachineX86_64;
    hdr.version   = 1U;
    hdr.entry     = 0x1000120ULL;
    hdr.phoff     = sizeof(Elf64Header);
    hdr.ehsize    = sizeof(Elf64Header);
    hdr.phentsize = sizeof(Elf64ProgramHeader);
    hdr.phnum     = 2U;

    Elf64ProgramHeader seg0 { };
    seg0.type   = kProgramTypeLoad;
    seg0.flags  = 5U;
    seg0.offset = 256U;
    seg0.vaddr  = 0x1000100ULL;
    seg0.paddr  = 0x1000100ULL;
    seg0.filesz = 64U;
    seg0.memsz  = 64U;
    seg0.align  = 4096ULL;

    Elf64ProgramHeader seg1 { };
    seg1.type   = kProgramTypeLoad;
    seg1.flags  = 6U;
    seg1.offset = 320U;
    seg1.vaddr  = 0x1002000ULL;
    seg1.paddr  = 0x1002000ULL;
    seg1.filesz = 32U;
    seg1.memsz  = 5000U;
    seg1.align  = 4096ULL;

    std::memcpy(image.data(), &hdr, sizeof(hdr));
    std::memcpy(image.data() + sizeof(hdr), &seg0, sizeof(seg0));
    std::memcpy(image.data() + sizeof(hdr) + sizeof(seg0), &seg1, sizeof(seg1));
    image[256] = 0x90U;
    image[320] = 0x42U;
    return image;
}

} // namespace

TEST(Elf64Test, ParsesValidLoadSpanAndIteratesSegments)
{
    const auto image = makeSyntheticElf();
    LoadSpan span { };
    EXPECT_EQ(Elf64Parser::computeLoadSpan(image, span), ParseError::Ok);
    EXPECT_EQ(span.physicalStart, 0x1000000ULL);
    EXPECT_EQ(span.physicalEnd, 0x1004000ULL);
    EXPECT_EQ(span.virtualStart, 0x1000000ULL);
    EXPECT_EQ(span.virtualEnd, 0x1004000ULL);
    EXPECT_EQ(span.entryAddress, 0x1000120ULL);
    EXPECT_EQ(span.loadableCount, 2U);

    size_t visited    = 0U;
    uint8_t firstByte = 0U;
    const auto err    = Elf64Parser::forEachLoadSegment(
        image, [&](const Elf64ProgramHeader& ph, victorios::types::Span<const uint8_t> payload) {
            if (visited == 0U) {
                EXPECT_EQ(ph.paddr, 0x1000100ULL);
                firstByte = payload[0];
            }
            ++visited;
        });
    EXPECT_EQ(err, ParseError::Ok);
    EXPECT_EQ(visited, 2U);
    EXPECT_EQ(firstByte, 0x90U);
}

TEST(Elf64Test, DetectsAllMalformedHeaderAndSegmentErrors)
{
    std::vector<uint8_t> tiny(16U, 0U);
    EXPECT_EQ(Elf64Parser::validate(tiny), ParseError::BufferTooSmall);

    auto badMagic = makeSyntheticElf();
    badMagic[0]   = 0x00U;
    EXPECT_EQ(Elf64Parser::validate(badMagic), ParseError::InvalidMagic);

    auto badClass = makeSyntheticElf();
    badClass[4]   = 1U;
    EXPECT_EQ(Elf64Parser::validate(badClass), ParseError::UnsupportedClass);

    auto badEndian = makeSyntheticElf();
    badEndian[5]   = 2U;
    EXPECT_EQ(Elf64Parser::validate(badEndian), ParseError::UnsupportedEndian);

    auto badMachine = makeSyntheticElf();
    Elf64Header hdr { };
    std::memcpy(&hdr, badMachine.data(), sizeof(hdr));
    hdr.machine = 3U;
    std::memcpy(badMachine.data(), &hdr, sizeof(hdr));
    EXPECT_EQ(Elf64Parser::validate(badMachine), ParseError::UnsupportedMachine);

    auto badPh = makeSyntheticElf();
    std::memcpy(&hdr, badPh.data(), sizeof(hdr));
    hdr.phoff = 10000ULL;
    std::memcpy(badPh.data(), &hdr, sizeof(hdr));
    EXPECT_EQ(Elf64Parser::validate(badPh), ParseError::InvalidProgramHeaderTable);

    auto noLoad = makeSyntheticElf();
    Elf64ProgramHeader seg { };
    std::memcpy(&seg, noLoad.data() + sizeof(Elf64Header), sizeof(seg));
    seg.type = 0U;
    std::memcpy(noLoad.data() + sizeof(Elf64Header), &seg, sizeof(seg));
    std::memcpy(noLoad.data() + sizeof(Elf64Header) + sizeof(seg), &seg, sizeof(seg));
    EXPECT_EQ(Elf64Parser::validate(noLoad), ParseError::NoLoadableSegments);

    auto badBounds = makeSyntheticElf();
    std::memcpy(&seg, badBounds.data() + sizeof(Elf64Header), sizeof(seg));
    seg.filesz = seg.memsz + 16U;
    std::memcpy(badBounds.data() + sizeof(Elf64Header), &seg, sizeof(seg));
    EXPECT_EQ(Elf64Parser::validate(badBounds), ParseError::SegmentOutOfBounds);

    auto zeroPh = makeSyntheticElf();
    std::memcpy(&hdr, zeroPh.data(), sizeof(hdr));
    hdr.phnum = 0U;
    std::memcpy(zeroPh.data(), &hdr, sizeof(hdr));
    EXPECT_EQ(Elf64Parser::validate(zeroPh), ParseError::InvalidProgramHeaderTable);

    auto badSegOffset = makeSyntheticElf();
    std::memcpy(&seg, badSegOffset.data() + sizeof(Elf64Header), sizeof(seg));
    seg.offset = badSegOffset.size() + 8U;
    std::memcpy(badSegOffset.data() + sizeof(Elf64Header), &seg, sizeof(seg));
    EXPECT_EQ(Elf64Parser::validate(badSegOffset), ParseError::SegmentOutOfBounds);

    auto addrOverflow = makeSyntheticElf();
    std::memcpy(&seg, addrOverflow.data() + sizeof(Elf64Header), sizeof(seg));
    seg.paddr = UINT64_MAX - 16ULL;
    std::memcpy(addrOverflow.data() + sizeof(Elf64Header), &seg, sizeof(seg));
    EXPECT_EQ(Elf64Parser::validate(addrOverflow), ParseError::SegmentOutOfBounds);

    auto zeroMem = makeSyntheticElf();
    std::memcpy(&seg, zeroMem.data() + sizeof(Elf64Header), sizeof(seg));
    seg.filesz = 0ULL;
    seg.memsz  = 0ULL;
    std::memcpy(zeroMem.data() + sizeof(Elf64Header), &seg, sizeof(seg));
    std::memcpy(zeroMem.data() + sizeof(Elf64Header) + sizeof(seg), &seg, sizeof(seg));
    LoadSpan unusedSpan { };
    EXPECT_EQ(Elf64Parser::computeLoadSpan(zeroMem, unusedSpan), ParseError::NoLoadableSegments);

    EXPECT_EQ(Elf64Parser::computeLoadSpan(tiny, unusedSpan), ParseError::BufferTooSmall);
    EXPECT_EQ(
        Elf64Parser::forEachLoadSegment(tiny, [](const Elf64ProgramHeader&, victorios::types::Span<const uint8_t>) { }),
        ParseError::BufferTooSmall);
}

TEST(Elf64Test, SkipsNonLoadableSegmentsWhenMixedWithLoadSegments)
{
    auto mixed = makeSyntheticElf();
    Elf64ProgramHeader noteSeg { };
    noteSeg.type = 4U; // PT_NOTE
    std::memcpy(mixed.data() + sizeof(Elf64Header) + sizeof(Elf64ProgramHeader), &noteSeg, sizeof(noteSeg));

    LoadSpan span { };
    EXPECT_EQ(Elf64Parser::computeLoadSpan(mixed, span), ParseError::Ok);
    EXPECT_EQ(span.loadableCount, 1U);

    size_t visited = 0U;
    EXPECT_EQ(Elf64Parser::forEachLoadSegment(
                  mixed, [&](const Elf64ProgramHeader&, victorios::types::Span<const uint8_t>) { ++visited; }),
        ParseError::Ok);
    EXPECT_EQ(visited, 1U);
}

namespace {

using victorios::elf::kObjectTypeDyn;
using victorios::elf::kObjectTypeExec;
using victorios::elf::kProgramTypeInterp;
using victorios::elf::kSegmentFlagExec;
using victorios::elf::kSegmentFlagRead;

// Build a minimal valid ELF64 image with one PT_LOAD segment and an optional PT_INTERP segment.
std::vector<uint8_t> makeInterpElf(uint16_t objectType, bool withInterp, const char* interpPath)
{
    const size_t pathLen = withInterp ? std::strlen(interpPath) + 1U : 0U;
    std::vector<uint8_t> image(sizeof(Elf64Header) + 2U * sizeof(Elf64ProgramHeader) + 64U + pathLen, 0U);

    Elf64Header hdr { };
    hdr.ident[0]  = kElfMagic0;
    hdr.ident[1]  = kElfMagic1;
    hdr.ident[2]  = kElfMagic2;
    hdr.ident[3]  = kElfMagic3;
    hdr.ident[4]  = kElfClass64;
    hdr.ident[5]  = kElfDataLittleEndian;
    hdr.type      = objectType;
    hdr.machine   = kElfMachineX86_64;
    hdr.version   = 1U;
    hdr.entry     = 0x1000100ULL;
    hdr.phoff     = sizeof(Elf64Header);
    hdr.ehsize    = sizeof(Elf64Header);
    hdr.phentsize = sizeof(Elf64ProgramHeader);
    hdr.phnum     = withInterp ? 2U : 1U;
    std::memcpy(image.data(), &hdr, sizeof(hdr));

    Elf64ProgramHeader load { };
    load.type   = kProgramTypeLoad;
    load.flags  = kSegmentFlagRead | kSegmentFlagExec;
    load.offset = sizeof(Elf64Header) + hdr.phnum * sizeof(Elf64ProgramHeader);
    load.vaddr  = 0x1000000ULL;
    load.paddr  = 0x1000000ULL;
    load.filesz = 64U;
    load.memsz  = 64U;
    load.align  = 4096ULL;
    std::memcpy(image.data() + sizeof(Elf64Header), &load, sizeof(load));

    if (withInterp) {
        Elf64ProgramHeader interp { };
        interp.type   = kProgramTypeInterp;
        interp.flags  = kSegmentFlagRead;
        interp.offset = load.offset + 64U;
        interp.filesz = pathLen;
        interp.memsz  = pathLen;
        interp.align  = 1ULL;
        std::memcpy(image.data() + sizeof(Elf64Header) + sizeof(Elf64ProgramHeader), &interp, sizeof(interp));
        std::memcpy(image.data() + interp.offset, interpPath, pathLen);
    }
    return image;
}

} // namespace

TEST(Elf64InterpTest, ReadsObjectTypeFromHeader)
{
    const auto execImage = makeInterpElf(kObjectTypeExec, false, nullptr);
    uint16_t type        = 0U;
    EXPECT_EQ(Elf64Parser::readObjectType(execImage, type), ParseError::Ok);
    EXPECT_EQ(type, kObjectTypeExec);

    const auto dynImage = makeInterpElf(kObjectTypeDyn, false, nullptr);
    EXPECT_EQ(Elf64Parser::readObjectType(dynImage, type), ParseError::Ok);
    EXPECT_EQ(type, kObjectTypeDyn);

    const std::vector<uint8_t> tiny(16U, 0U);
    EXPECT_EQ(Elf64Parser::readObjectType(tiny, type), ParseError::BufferTooSmall);

    auto badMagic = makeInterpElf(kObjectTypeExec, false, nullptr);
    badMagic[0]   = 0U;
    EXPECT_EQ(Elf64Parser::readObjectType(badMagic, type), ParseError::InvalidMagic);
}

TEST(Elf64InterpTest, ExtractsInterpPathWhenPresent)
{
    const auto image = makeInterpElf(kObjectTypeDyn, true, "/lib/ld-victorios.so.1");
    victorios::types::Span<const uint8_t> interp { };
    ASSERT_EQ(Elf64Parser::extractInterpSpan(image, interp), ParseError::Ok);
    ASSERT_EQ(interp.size(), std::strlen("/lib/ld-victorios.so.1") + 1U);
    EXPECT_STREQ(reinterpret_cast<const char*>(interp.data()), "/lib/ld-victorios.so.1");
}

TEST(Elf64InterpTest, ReportsEmptySpanWithoutInterpSegment)
{
    const auto image = makeInterpElf(kObjectTypeExec, false, nullptr);
    victorios::types::Span<const uint8_t> interp { };
    EXPECT_EQ(Elf64Parser::extractInterpSpan(image, interp), ParseError::Ok);
    EXPECT_TRUE(interp.empty());
}

TEST(Elf64InterpTest, RejectsInvalidInterpPaths)
{
    victorios::types::Span<const uint8_t> interp { };

    auto noNull                = makeInterpElf(kObjectTypeDyn, true, "/lib/ld.so");
    noNull[noNull.size() - 1U] = 'X';
    EXPECT_EQ(Elf64Parser::extractInterpSpan(noNull, interp), ParseError::InvalidInterpPath);

    const auto emptyPath = makeInterpElf(kObjectTypeDyn, true, "");
    EXPECT_EQ(Elf64Parser::extractInterpSpan(emptyPath, interp), ParseError::InvalidInterpPath);

    auto badOffset = makeInterpElf(kObjectTypeDyn, true, "/lib/ld.so");
    Elf64ProgramHeader interpPh { };
    std::memcpy(&interpPh, badOffset.data() + sizeof(Elf64Header) + sizeof(Elf64ProgramHeader), sizeof(interpPh));
    interpPh.offset = 100000ULL;
    std::memcpy(badOffset.data() + sizeof(Elf64Header) + sizeof(Elf64ProgramHeader), &interpPh, sizeof(interpPh));
    EXPECT_EQ(Elf64Parser::extractInterpSpan(badOffset, interp), ParseError::SegmentOutOfBounds);

    const std::vector<uint8_t> tiny(16U, 0U);
    EXPECT_EQ(Elf64Parser::extractInterpSpan(tiny, interp), ParseError::BufferTooSmall);
}

TEST(Elf64Test, RejectsVaddrWraparoundAlignOverflowAndOverlappingLoadSegments)
{
    auto vaddrWrap = makeSyntheticElf();
    Elf64ProgramHeader seg { };
    std::memcpy(&seg, vaddrWrap.data() + sizeof(Elf64Header), sizeof(seg));
    seg.vaddr = UINT64_MAX - 16ULL;
    std::memcpy(vaddrWrap.data() + sizeof(Elf64Header), &seg, sizeof(seg));
    EXPECT_EQ(Elf64Parser::validate(vaddrWrap), ParseError::SegmentOutOfBounds);

    auto alignOverflow = makeSyntheticElf();
    std::memcpy(&seg, alignOverflow.data() + sizeof(Elf64Header), sizeof(seg));
    seg.vaddr  = UINT64_MAX - 512ULL;
    seg.paddr  = seg.vaddr;
    seg.memsz  = 256ULL;
    seg.filesz = 0ULL;
    std::memcpy(alignOverflow.data() + sizeof(Elf64Header), &seg, sizeof(seg));
    EXPECT_EQ(Elf64Parser::validate(alignOverflow), ParseError::SegmentOutOfBounds);

    auto overlap = makeSyntheticElf();
    std::memcpy(&seg, overlap.data() + sizeof(Elf64Header), sizeof(seg));
    Elf64ProgramHeader seg2 = seg;
    seg2.vaddr              = seg.vaddr + 128ULL;
    seg2.paddr              = seg.paddr + 128ULL;
    std::memcpy(overlap.data() + sizeof(Elf64Header) + sizeof(seg), &seg2, sizeof(seg2));
    EXPECT_EQ(Elf64Parser::validate(overlap), ParseError::SegmentOutOfBounds);
}

TEST(Elf64Test, ExtractProgramHeaderInfoValidatesPtPhdrInsidePtLoad)
{
    using victorios::elf::kProgramTypePhdr;
    using victorios::elf::ProgramHeaderInfo;

    std::vector<uint8_t> image(sizeof(Elf64Header) + 2U * sizeof(Elf64ProgramHeader) + 256U, 0U);
    Elf64Header hdr { };
    hdr.ident[0]  = kElfMagic0;
    hdr.ident[1]  = kElfMagic1;
    hdr.ident[2]  = kElfMagic2;
    hdr.ident[3]  = kElfMagic3;
    hdr.ident[4]  = kElfClass64;
    hdr.ident[5]  = kElfDataLittleEndian;
    hdr.type      = kObjectTypeDyn;
    hdr.machine   = kElfMachineX86_64;
    hdr.version   = 1U;
    hdr.entry     = 0x100ULL;
    hdr.phoff     = sizeof(Elf64Header);
    hdr.ehsize    = sizeof(Elf64Header);
    hdr.phentsize = sizeof(Elf64ProgramHeader);
    hdr.phnum     = 2U;
    std::memcpy(image.data(), &hdr, sizeof(hdr));

    Elf64ProgramHeader load { };
    load.type   = kProgramTypeLoad;
    load.flags  = kSegmentFlagRead | kSegmentFlagExec;
    load.offset = 0ULL;
    load.vaddr  = 0x400000ULL;
    load.paddr  = 0x400000ULL;
    load.filesz = image.size();
    load.memsz  = image.size();
    load.align  = 4096ULL;
    std::memcpy(image.data() + sizeof(Elf64Header), &load, sizeof(load));

    Elf64ProgramHeader phdrSeg { };
    phdrSeg.type   = kProgramTypePhdr;
    phdrSeg.flags  = kSegmentFlagRead;
    phdrSeg.offset = sizeof(Elf64Header);
    phdrSeg.vaddr  = 0x400000ULL + sizeof(Elf64Header);
    phdrSeg.filesz = 2U * sizeof(Elf64ProgramHeader);
    phdrSeg.memsz  = 2U * sizeof(Elf64ProgramHeader);
    phdrSeg.align  = 8ULL;
    std::memcpy(image.data() + sizeof(Elf64Header) + sizeof(Elf64ProgramHeader), &phdrSeg, sizeof(phdrSeg));

    ProgramHeaderInfo info { };
    ASSERT_EQ(Elf64Parser::extractProgramHeaderInfo(image, info), ParseError::Ok);
    EXPECT_EQ(info.phdrVaddr, 0x400000ULL + sizeof(Elf64Header));

    // PT_PHDR outside all PT_LOAD segments must be rejected.
    phdrSeg.vaddr = 0x900000ULL;
    std::memcpy(image.data() + sizeof(Elf64Header) + sizeof(Elf64ProgramHeader), &phdrSeg, sizeof(phdrSeg));
    EXPECT_EQ(Elf64Parser::extractProgramHeaderInfo(image, info), ParseError::SegmentOutOfBounds);

    // PT_PHDR with vaddr + tableBytes overflow must be rejected.
    phdrSeg.vaddr = UINT64_MAX - 8ULL;
    std::memcpy(image.data() + sizeof(Elf64Header) + sizeof(Elf64ProgramHeader), &phdrSeg, sizeof(phdrSeg));
    EXPECT_EQ(Elf64Parser::extractProgramHeaderInfo(image, info), ParseError::SegmentOutOfBounds);
}
