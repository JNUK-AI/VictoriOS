#include "victorios/elf/Elf64.hpp"
#include "victorios/elf/RelocateOps.hpp"

#include <assert.h>
#include <stdint.h>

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
    return static_cast<uint64_t>(p[0])
        | (static_cast<uint64_t>(p[1]) << 8U)
        | (static_cast<uint64_t>(p[2]) << 16U)
        | (static_cast<uint64_t>(p[3]) << 24U)
        | (static_cast<uint64_t>(p[4]) << 32U)
        | (static_cast<uint64_t>(p[5]) << 40U)
        | (static_cast<uint64_t>(p[6]) << 48U)
        | (static_cast<uint64_t>(p[7]) << 56U);
}

int main()
{
    static_assert(sizeof(Elf64Header) == 64U);
    static_assert(sizeof(Elf64ProgramHeader) == 56U);

    // 1. Undersized buffer rejected by Elf64Parser before reading header fields.
    uint8_t img[64] { };
    assert(Elf64Parser::validate(Span<const uint8_t>(img, 16U)) == ParseError::BufferTooSmall);

    uint16_t objType = 0U;
    assert(Elf64Parser::readObjectType(Span<const uint8_t>(img, 16U), objType)
        == ParseError::BufferTooSmall);
    assert(Elf64Parser::readObjectType(Span<const uint8_t>(img, sizeof(img)), objType)
        == ParseError::InvalidMagic);

    // 2. RelocateOps bounds, overflow, and exact byte serialization checks.
    uint8_t target[8] { };
    assert(RelocateOps::applyOne(kRelocAbsolute64, 0, 0ULL, 0ULL, 0ULL, Span<uint8_t>(target, 4U))
        == RelocError::TargetOutOfBounds);
    assert(RelocateOps::applyOne(kRelocPc32, 0, 0x1000000000ULL, 0ULL, 0ULL, Span<uint8_t>(target, 4U))
        == RelocError::Overflow);
    assert(RelocateOps::applyOne(99U, 0, 0ULL, 0ULL, 0ULL, Span<uint8_t>(target, 8U))
        == RelocError::UnsupportedType);

    assert(RelocateOps::applyOne(kRelocAbsolute64, 4, 0x1000ULL, 0x2000ULL, 0ULL, Span<uint8_t>(target, 8U))
        == RelocError::Ok);
    assert(readLe64(target) == 0x1004ULL);

    assert(RelocateOps::applyOne(kRelocRelative, 0x10, 0ULL, 0x2000ULL, 0ULL, Span<uint8_t>(target, 8U))
        == RelocError::Ok);
    assert(readLe64(target) == 0x2010ULL);

    assert(RelocateOps::applyOne(kRelocGlobDat, 0, 0x3344ULL, 0ULL, 0ULL, Span<uint8_t>(target, 8U))
        == RelocError::Ok);
    assert(readLe64(target) == 0x3344ULL);

    assert(RelocateOps::applyTlsOne(kRelocDtpMod64, 0, 7ULL, 0ULL, -64, Span<uint8_t>(target, 8U))
        == RelocError::Ok);
    assert(readLe64(target) == 7ULL);

    assert(RelocateOps::applyTlsOne(kRelocDtpOff64, 8, 7ULL, 16ULL, -64, Span<uint8_t>(target, 8U))
        == RelocError::Ok);
    assert(readLe64(target) == 24ULL);

    assert(RelocateOps::applyTlsOne(kRelocTpOff64, 4, 7ULL, 16ULL, -64, Span<uint8_t>(target, 8U))
        == RelocError::Ok);
    assert(static_cast<int64_t>(readLe64(target)) == -44);

    // 3. Reject invalid magic/class/data/machine constants.
    assert(kElfMagic0 == 0x7FU && kElfMagic1 == 'E' && kElfMagic2 == 'L' && kElfMagic3 == 'F');
    assert(kElfClass64 == 2U && kElfDataLittleEndian == 1U && kElfMachineX86_64 == 62U);
    assert(kObjectTypeExec == 2U);

#ifdef VICTORIOS_BMC_VACUITY_PROBE
    assert(false);
#endif
    return 0;
}
