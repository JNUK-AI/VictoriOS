#pragma once

#include "victorios/elf/Elf64.hpp"
#include "victorios/types/Freestanding.hpp"

#include <stddef.h>
#include <stdint.h>

/// @brief Eager x86_64 relocation application for the ELF64 runtime linker.
namespace victorios::elf {

/// @brief Relocation type that writes nothing (`R_X86_64_NONE`).
inline constexpr uint32_t kRelocNone = 0U;
/// @brief Relocation type that writes symbol plus addend (`R_X86_64_64`).
inline constexpr uint32_t kRelocAbsolute64 = 1U;
/// @brief Relocation type that writes a 32-bit program counter offset (`R_X86_64_PC32`).
inline constexpr uint32_t kRelocPc32 = 2U;
/// @brief Relocation type that writes a 32-bit procedure linkage offset (`R_X86_64_PLT32`).
inline constexpr uint32_t kRelocPlt32 = 4U;
/// @brief Relocation type that writes the symbol address (`R_X86_64_GLOB_DAT`).
inline constexpr uint32_t kRelocGlobDat = 6U;
/// @brief Relocation type that eagerly binds one procedure link slot (`R_X86_64_JUMP_SLOT`).
inline constexpr uint32_t kRelocJumpSlot = 7U;
/// @brief Relocation type that writes load bias plus addend (`R_X86_64_RELATIVE`).
inline constexpr uint32_t kRelocRelative = 8U;
/// @brief Relocation type that writes the `TLS` module identifier (`R_X86_64_DTPMOD64`).
inline constexpr uint32_t kRelocDtpMod64 = 16U;
/// @brief Relocation type that writes the `TLS` block-relative offset (`R_X86_64_DTPOFF64`).
inline constexpr uint32_t kRelocDtpOff64 = 17U;
/// @brief Relocation type that writes the `TP`-relative static `TLS` offset (`R_X86_64_TPOFF64`).
inline constexpr uint32_t kRelocTpOff64 = 18U;

/// @brief Error codes that RelocateOps operations return.
/// @satisfies VICTORIOS-ELF-001-06
enum class RelocError : uint8_t {
    /// @brief Relocation applied without errors.
    Ok = 0U,
    /// @brief Relocation type is outside the supported eager set.
    UnsupportedType = 1U,
    /// @brief Target span is smaller than the relocation field width.
    TargetOutOfBounds = 2U,
    /// @brief Relocation array size is not a multiple of Elf64Rela.
    RelaOutOfBounds = 3U,
    /// @brief Program counter value does not fit a signed 32-bit field.
    Overflow = 4U
};

/// @brief Input parameters for applying one standard x86_64 ELF64 relocation.
/// @satisfies VICTORIOS-ELF-001-06
struct RelocRequest {
    /// @brief Relocation type constant such as kRelocAbsolute64.
    uint32_t type { 0U };
    /// @brief Explicit addend A from the relocation entry.
    int64_t addend { 0LL };
    /// @brief Resolved symbol address S, or zero for kRelocRelative.
    uint64_t symbolValue { 0ULL };
    /// @brief Load bias B of the object that owns the target.
    uint64_t base { 0ULL };
    /// @brief Runtime address P of the relocation target.
    uint64_t place { 0ULL };
};

/// @brief Input parameters for applying one x86_64 TLS ELF64 relocation.
/// @satisfies VICTORIOS-ELF-001-06
struct TlsRelocRequest {
    /// @brief TLS relocation type constant.
    uint32_t type { 0U };
    /// @brief Explicit addend A from the relocation entry.
    int64_t addend { 0LL };
    /// @brief Assigned dynamic thread vector (`DTV`) module identifier of the defining object.
    uint64_t moduleId { 0ULL };
    /// @brief Symbol value relative to the start of its `PT_TLS` block.
    uint64_t symTlsOffset { 0ULL };
    /// @brief Signed offset of the defining module block from the thread pointer.
    int64_t tpOffset { 0LL };
};

/// @brief Freestanding application of elf64 Rela relocations to loaded objects.
/// @satisfies VICTORIOS-ELF-001-06
class RelocateOps {
public:
    /// @brief Apply one relocation value to a target byte span.
    /// @param req Relocation type, addend, symbol, base, and place parameters.
    /// @param target Writable bytes at the relocation target.
    /// @return RelocError::Ok on success, or the failure reason.
    static constexpr RelocError applyOne(RelocRequest req, victorios::types::Span<uint8_t> target) noexcept
    {
        if (req.type == kRelocNone)
            return RelocError::Ok;
        if ((req.type == kRelocPc32) || (req.type == kRelocPlt32))
            return applyPcRelative32(req, target);
        return applyWidth64(req, target);
    }

    /// @brief Check whether `type` is an `x86_64` `TLS` relocation.
    /// @param type Relocation type constant.
    /// @return True for `DTPMOD64`, `DTPOFF64`, and `TPOFF64`.
    static constexpr bool isTlsRelocation(uint32_t type) noexcept
    {
        return (type == kRelocDtpMod64) || (type == kRelocDtpOff64) || (type == kRelocTpOff64);
    }

    /// @brief Apply one `x86_64` `TLS` relocation to a target byte span.
    /// @param req TLS relocation type, addend, module, and offset parameters.
    /// @param target Writable bytes at the relocation target.
    /// @return `RelocError::Ok` on success, or the failure reason.
    static constexpr RelocError applyTlsOne(TlsRelocRequest req, victorios::types::Span<uint8_t> target) noexcept
    {
        if (target.size() < 8U)
            return RelocError::TargetOutOfBounds;
        switch (req.type) {
        case kRelocDtpMod64:
            writeU64(target, req.moduleId);
            return RelocError::Ok;
        case kRelocDtpOff64:
            writeU64(target, req.symTlsOffset + static_cast<uint64_t>(req.addend));
            return RelocError::Ok;
        case kRelocTpOff64:
            writeU64(target, static_cast<uint64_t>(req.tpOffset + static_cast<int64_t>(req.symTlsOffset) + req.addend));
            return RelocError::Ok;
        default:
            return RelocError::UnsupportedType;
        }
    }

    /// @brief Apply every relocation in a raw Elf64Rela array.
    /// @tparam ResolveCallback Callable that maps a symbol index to its resolved address.
    /// @param relaBytes Raw bytes of consecutive Elf64Rela records.
    /// @param base Load bias B of the object that owns the targets.
    /// @param objectBias Runtime load address of the object.
    /// @param objectBytes Writable bytes of the loaded object at bias zero.
    /// @param resolve Functor that accepts a symbol index and returns its resolved address S.
    /// @return RelocError::Ok when every entry applied, or the first failure reason.
    template <typename ResolveCallback>
    static constexpr RelocError applyAll(victorios::types::Span<const uint8_t> relaBytes, uint64_t base,
        uint64_t objectBias, victorios::types::Span<uint8_t> objectBytes, ResolveCallback&& resolve) noexcept
    {
        if (relaBytes.size() % sizeof(Elf64Rela) != 0U)
            return RelocError::RelaOutOfBounds;
        const size_t count = relaBytes.size() / sizeof(Elf64Rela);
        for (size_t i = 0U; i < count; ++i) {
            const Elf64Rela rela       = readElfStruct<Elf64Rela>(relaBytes, i * sizeof(Elf64Rela));
            const uint32_t type        = static_cast<uint32_t>(rela.info & 0xFFFFFFFFU);
            const uint32_t symbolIndex = static_cast<uint32_t>(rela.info >> 32U);
            uint64_t symbolValue       = 0ULL;
            if ((type != kRelocNone) && (type != kRelocRelative))
                symbolValue = resolve(symbolIndex);
            const RelocRequest req { type, rela.addend, symbolValue, base, objectBias + rela.offset };
            const victorios::types::Span<uint8_t> target = objectBytes.subspan(static_cast<size_t>(rela.offset), 8U);
            const RelocError err                         = applyOne(req, target);
            if (err != RelocError::Ok)
                return err;
        }
        return RelocError::Ok;
    }

private:
    /// @brief Apply one 64-bit relocation to an 8-byte target span.
    /// @param req Relocation request parameters.
    /// @param target Writable bytes at the relocation target.
    /// @return RelocError::Ok on success, or an error code.
    static constexpr RelocError applyWidth64(RelocRequest req, victorios::types::Span<uint8_t> target) noexcept
    {
        uint64_t value = 0ULL;
        switch (req.type) {
        case kRelocAbsolute64:
        case kRelocJumpSlot:
            value = req.symbolValue + static_cast<uint64_t>(req.addend);
            break;
        case kRelocGlobDat:
            value = req.symbolValue;
            break;
        case kRelocRelative:
            value = req.base + static_cast<uint64_t>(req.addend);
            break;
        default:
            return RelocError::UnsupportedType;
        }
        if (target.size() < 8U)
            return RelocError::TargetOutOfBounds;
        writeU64(target, value);
        return RelocError::Ok;
    }

    /// @brief Apply one signed 32-bit program-counter-relative relocation.
    /// @param req Relocation request parameters.
    /// @param target Writable bytes at the relocation target.
    /// @return RelocError::Ok on success, or an error code.
    static constexpr RelocError applyPcRelative32(RelocRequest req, victorios::types::Span<uint8_t> target) noexcept
    {
        if (target.size() < 4U)
            return RelocError::TargetOutOfBounds;
        const int64_t value = static_cast<int64_t>(req.symbolValue) + req.addend - static_cast<int64_t>(req.place);
        if ((value < INT32_MIN) || (value > INT32_MAX))
            return RelocError::Overflow;
        writeU32(target, static_cast<uint32_t>(static_cast<int32_t>(value)));
        return RelocError::Ok;
    }
    /// @brief Write one little-endian 64-bit word into a target span.
    /// @param target Writable bytes at the relocation target.
    /// @param value Value to write.
    static constexpr void writeU64(victorios::types::Span<uint8_t> target, uint64_t value) noexcept
    {
        for (size_t i = 0U; i < 8U; ++i)
            target[i] = static_cast<uint8_t>(value >> (i * 8U));
    }

    /// @brief Write one little-endian 32-bit word into a target span.
    /// @param target Writable bytes at the relocation target.
    /// @param value Value to write.
    static constexpr void writeU32(victorios::types::Span<uint8_t> target, uint32_t value) noexcept
    {
        for (size_t i = 0U; i < 4U; ++i)
            target[i] = static_cast<uint8_t>(value >> (i * 8U));
    }
};

} // namespace victorios::elf
