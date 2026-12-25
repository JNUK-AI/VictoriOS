#include "victorios/elf/Elf64.hpp"
#include "victorios/elf/RelocateOps.hpp"
#include "victorios/elf/TlsOps.hpp"

#include <assert.h>
#include <stdint.h>

extern "C" uint64_t __VERIFIER_nondet_ulong(void);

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
using victorios::elf::kObjectTypeExec;
using victorios::elf::kRelocAbsolute64;
using victorios::elf::kRelocDtpMod64;
using victorios::elf::kRelocDtpOff64;
using victorios::elf::kRelocGlobDat;
using victorios::elf::kRelocPc32;
using victorios::elf::kRelocRelative;
using victorios::elf::kRelocTpOff64;
using victorios::elf::ParseError;
using victorios::elf::RelocateOps;
using victorios::elf::RelocError;
using victorios::types::Span;

static uint64_t readLe64(const uint8_t* p) noexcept
{
    return static_cast<uint64_t>(p[0]) | (static_cast<uint64_t>(p[1]) << 8U) | (static_cast<uint64_t>(p[2]) << 16U)
        | (static_cast<uint64_t>(p[3]) << 24U) | (static_cast<uint64_t>(p[4]) << 32U)
        | (static_cast<uint64_t>(p[5]) << 40U) | (static_cast<uint64_t>(p[6]) << 48U)
        | (static_cast<uint64_t>(p[7]) << 56U);
}

static constexpr void writeLe16(uint8_t* dst, size_t off, uint16_t v) noexcept
{
    dst[off] = static_cast<uint8_t>(v & 0xFFU);
    dst[off + 1U] = static_cast<uint8_t>((v >> 8U) & 0xFFU);
}

static constexpr void writeLe32(uint8_t* dst, size_t off, uint32_t v) noexcept
{
    for (size_t i = 0U; i < 4U; ++i)
        dst[off + i] = static_cast<uint8_t>((v >> (i * 8U)) & 0xFFU);
}

static constexpr void writeLe64(uint8_t* dst, size_t off, uint64_t v) noexcept
{
    for (size_t i = 0U; i < 8U; ++i)
        dst[off + i] = static_cast<uint8_t>((v >> (i * 8U)) & 0xFFU);
}

static constexpr ParseError checkSyntheticPtPhdr(uint64_t phdrVaddr) noexcept
{
    constexpr size_t kImgSize = sizeof(Elf64Header) + 2U * sizeof(Elf64ProgramHeader) + 64U;
    uint8_t img[kImgSize] {};
    img[0] = kElfMagic0;
    img[1] = kElfMagic1;
    img[2] = kElfMagic2;
    img[3] = kElfMagic3;
    img[4] = kElfClass64;
    img[5] = kElfDataLittleEndian;
    writeLe16(img, 16U, victorios::elf::kObjectTypeDyn);
    writeLe16(img, 18U, kElfMachineX86_64);
    writeLe32(img, 20U, 1U);
    writeLe64(img, 32U, sizeof(Elf64Header));
    writeLe16(img, 52U, sizeof(Elf64Header));
    writeLe16(img, 54U, sizeof(Elf64ProgramHeader));
    writeLe16(img, 56U, 2U);

    constexpr size_t ph0 = sizeof(Elf64Header);
    writeLe32(img, ph0 + 0U, victorios::elf::kProgramTypeLoad);
    writeLe32(img, ph0 + 4U, victorios::elf::kSegmentFlagRead);
    writeLe64(img, ph0 + 8U, 0ULL);
    writeLe64(img, ph0 + 16U, 0x400000ULL);
    writeLe64(img, ph0 + 24U, 0x400000ULL);
    writeLe64(img, ph0 + 32U, kImgSize);
    writeLe64(img, ph0 + 40U, kImgSize);
    writeLe64(img, ph0 + 48U, 4096ULL);

    constexpr size_t ph1 = sizeof(Elf64Header) + sizeof(Elf64ProgramHeader);
    writeLe32(img, ph1 + 0U, victorios::elf::kProgramTypePhdr);
    writeLe32(img, ph1 + 4U, victorios::elf::kSegmentFlagRead);
    writeLe64(img, ph1 + 8U, sizeof(Elf64Header));
    writeLe64(img, ph1 + 16U, phdrVaddr);
    writeLe64(img, ph1 + 32U, 2U * sizeof(Elf64ProgramHeader));
    writeLe64(img, ph1 + 40U, 2U * sizeof(Elf64ProgramHeader));
    writeLe64(img, ph1 + 48U, 8ULL);

    victorios::elf::ProgramHeaderInfo phInfo {};
    return Elf64Parser::extractProgramHeaderInfo(Span<const uint8_t>(img, kImgSize), phInfo);
}

int main()
{
    static_assert(sizeof(Elf64Header) == 64U);
    static_assert(sizeof(Elf64ProgramHeader) == 56U);
    static_assert(checkSyntheticPtPhdr(0x400000ULL + sizeof(Elf64Header)) == ParseError::Ok);
    static_assert(checkSyntheticPtPhdr(0x800000ULL) == ParseError::SegmentOutOfBounds);

    // 1. Undersized buffer rejected by Elf64Parser before reading header fields.
    uint8_t img[64] {};
    assert(Elf64Parser::validate(Span<const uint8_t>(img, 16U)) == ParseError::BufferTooSmall);

    uint16_t objType = 0U;
    assert(Elf64Parser::readObjectType(Span<const uint8_t>(img, 16U), objType) == ParseError::BufferTooSmall);
    assert(Elf64Parser::readObjectType(Span<const uint8_t>(img, sizeof(img)), objType) == ParseError::InvalidMagic);

    // 2. RelocateOps bounds, overflow, and exact byte serialization checks.
    uint8_t target[8] {};
    assert(RelocateOps::applyOne({ kRelocAbsolute64, 0, 0ULL, 0ULL, 0ULL }, Span<uint8_t>(target, 4U))
        == RelocError::TargetOutOfBounds);
    assert(RelocateOps::applyOne({ kRelocPc32, 0, 0x1000000000ULL, 0ULL, 0ULL }, Span<uint8_t>(target, 4U))
        == RelocError::Overflow);
    assert(
        RelocateOps::applyOne({ 99U, 0, 0ULL, 0ULL, 0ULL }, Span<uint8_t>(target, 8U)) == RelocError::UnsupportedType);

    assert(RelocateOps::applyOne({ kRelocAbsolute64, 4, 0x1000ULL, 0x2000ULL, 0ULL }, Span<uint8_t>(target, 8U))
        == RelocError::Ok);
    assert(readLe64(target) == 0x1004ULL);

    assert(RelocateOps::applyOne({ kRelocRelative, 0x10, 0ULL, 0x2000ULL, 0ULL }, Span<uint8_t>(target, 8U))
        == RelocError::Ok);
    assert(readLe64(target) == 0x2010ULL);

    assert(RelocateOps::applyOne({ kRelocGlobDat, 0, 0x3344ULL, 0ULL, 0ULL }, Span<uint8_t>(target, 8U))
        == RelocError::Ok);
    assert(readLe64(target) == 0x3344ULL);

    assert(
        RelocateOps::applyTlsOne({ kRelocDtpMod64, 0, 7ULL, 0ULL, -64 }, Span<uint8_t>(target, 8U)) == RelocError::Ok);
    assert(readLe64(target) == 7ULL);

    assert(
        RelocateOps::applyTlsOne({ kRelocDtpOff64, 8, 7ULL, 16ULL, -64 }, Span<uint8_t>(target, 8U)) == RelocError::Ok);
    assert(readLe64(target) == 24ULL);

    assert(
        RelocateOps::applyTlsOne({ kRelocTpOff64, 4, 7ULL, 16ULL, -64 }, Span<uint8_t>(target, 8U)) == RelocError::Ok);
    assert(static_cast<int64_t>(readLe64(target)) == -44);

    // 3. Reject invalid magic/class/data/machine constants.
    assert(kElfMagic0 == 0x7FU && kElfMagic1 == 'E' && kElfMagic2 == 'L' && kElfMagic3 == 'F');
    assert(kElfClass64 == 2U && kElfDataLittleEndian == 1U && kElfMachineX86_64 == 62U);
    assert(kObjectTypeExec == 2U);

    // 4. Reject PT_TLS filesz > memsz and vaddr + memsz wraparound.
    Elf64ProgramHeader tlsBad {};
    tlsBad.type = victorios::elf::kProgramTypeTls;
    tlsBad.vaddr = 0x1000ULL;
    tlsBad.filesz = 64ULL;
    tlsBad.memsz = 32ULL;
    tlsBad.align = 8ULL;
    victorios::elf::TlsSegmentInfo tlsInfo {};
    assert(victorios::elf::TlsOps::parseTlsSegmentPhdrs(Span<const Elf64ProgramHeader>(&tlsBad, 1U), tlsInfo)
        == victorios::elf::TlsError::SizeOverflow);
    tlsBad.vaddr = UINT64_MAX - 8ULL;
    tlsBad.filesz = 16ULL;
    tlsBad.memsz = 32ULL;
    assert(victorios::elf::TlsOps::parseTlsSegmentPhdrs(Span<const Elf64ProgramHeader>(&tlsBad, 1U), tlsInfo)
        == victorios::elf::TlsError::SizeOverflow);

    // 5. Symbolic PT_TLS filesz > memsz rejection.
    const uint64_t symFileSz = __VERIFIER_nondet_ulong();
    const uint64_t symMemSz = __VERIFIER_nondet_ulong();
    if (symFileSz > symMemSz) {
        tlsBad.vaddr = 0x1000ULL;
        tlsBad.filesz = symFileSz;
        tlsBad.memsz = symMemSz;
        assert(victorios::elf::TlsOps::parseTlsSegmentPhdrs(Span<const Elf64ProgramHeader>(&tlsBad, 1U), tlsInfo)
            == victorios::elf::TlsError::SizeOverflow);
    }

    // 6. Symbolic verification of PT_PHDR containment inside PT_LOAD segments.
    const uint64_t symPhdrVaddr = __VERIFIER_nondet_ulong();
    const uint64_t symTableBytes = __VERIFIER_nondet_ulong();
    const uint64_t symLoadVaddr = __VERIFIER_nondet_ulong();
    const uint64_t symLoadMemsz = __VERIFIER_nondet_ulong();
    const bool inLoad = Elf64Parser::isPhdrRangeInLoadSegment(symPhdrVaddr, symTableBytes, symLoadVaddr, symLoadMemsz);
    if (symLoadMemsz == 0ULL || symPhdrVaddr > UINT64_MAX - symTableBytes || symLoadVaddr > UINT64_MAX - symLoadMemsz) {
        assert(!inLoad);
    } else if (symPhdrVaddr >= symLoadVaddr && (symPhdrVaddr + symTableBytes) <= (symLoadVaddr + symLoadMemsz)) {
        assert(inLoad);
    } else {
        assert(!inLoad);
    }

#ifdef VICTORIOS_BMC_VACUITY_PROBE
#if defined(CPROVER)
    __CPROVER_assert(0, "VANGUARD_VACUITY_PROBE");
#else
    __ESBMC_assert(0, "VANGUARD_VACUITY_PROBE");
#endif
#endif
    return 0;
}
