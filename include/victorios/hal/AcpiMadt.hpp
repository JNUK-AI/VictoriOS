#pragma once

#include "victorios/types/Freestanding.hpp"

#include <stddef.h>
#include <stdint.h>

namespace victorios::hal {

/// @brief Concept providing read-only virtual pointers from physical ACPI table addresses.
template <typename T>
concept PhysReadBackend = requires(uint64_t phys) {
    { T::readPtr(phys) } -> victorios::types::SameAs<const void*>;
};

/// @brief ACPI Root System Description Pointer (`RSDP`) signature length in bytes.
inline constexpr size_t kAcpiRsdpSigLen = 8U;

/// @brief ACPI RSDP v1 checksum byte length covering signature through Root System Description Table (`RSDT`) pointer.
inline constexpr size_t kAcpiRsdpV1Len = 20U;

/// @brief Maximum Input/Output Advanced Programmable Interrupt Controller (`IOAPIC`) descriptors stored in `MadtInfo`.
inline constexpr size_t kMaxMadtIoApics = 4U;

/// @brief Maximum Interrupt Source Override (`ISO`) entries stored in `MadtInfo`.
inline constexpr size_t kMaxMadtIsos = 16U;

/// @brief Maximum processor Local Advanced Programmable Interrupt Controller (`LAPIC`) identifiers stored in
/// `MadtInfo`.
inline constexpr size_t kMaxMadtCpus = 16U;

/// @brief ACPI Multiple `APIC` Description Table (`MADT`) entry type for processor Local `APIC`.
inline constexpr uint8_t kMadtEntryLocalApic = 0U;

/// @brief ACPI MADT entry type for an IOAPIC controller.
inline constexpr uint8_t kMadtEntryIoApic = 1U;

/// @brief ACPI MADT entry type for an Industry Standard Architecture (`ISA`) Interrupt Source Override.
inline constexpr uint8_t kMadtEntryIso = 2U;

/// @brief ACPI MADT entry type for a 64-bit Local `APIC` address override.
inline constexpr uint8_t kMadtEntryLocalApicOverride = 5U;

/// @brief ACPI processor enabled flag in Local `APIC` flags word.
inline constexpr uint32_t kMadtLocalApicEnabled = 1U << 0U;

/// @brief Packed ACPI Root System Description Pointer (`RSDP`) layout (`ACPI` 1.0 and 2.0+).
/// @satisfies VICTORIOS-SMP-001-01
struct [[gnu::packed]] AcpiRsdp {
    /// @brief Eight-byte ASCII signature `"RSD PTR "`.
    char signature[8];
    /// @brief Checksum byte over the first `20` bytes.
    uint8_t checksum;
    /// @brief Six-byte Original Equipment Manufacturer (`OEM`) identifier.
    char oemId[6];
    /// @brief Specification revision (`0` for `ACPI` 1.0, `>= 2` for `ACPI` 2.0+).
    uint8_t revision;
    /// @brief 32-bit physical address of the Root System Description Table (`RSDT`).
    uint32_t rsdtAddress;
    /// @brief Total table length including extended fields (`ACPI` 2.0+).
    uint32_t length;
    /// @brief 64-bit physical address of the Extended System Description Table (`XSDT`).
    uint64_t xsdtAddress;
    /// @brief Checksum byte covering the extended `RSDP` structure.
    uint8_t extChecksum;
    /// @brief Reserved padding bytes.
    uint8_t reserved[3];
};

static_assert(sizeof(AcpiRsdp) == 36U, "AcpiRsdp must be 36 bytes");

/// @brief Common packed header shared by all ACPI System Description Table (`SDT`) structures.
/// @satisfies VICTORIOS-SMP-001-01
struct [[gnu::packed]] AcpiSdtHeader {
    /// @brief Four-byte ASCII table signature such as `"RSDT"`, `"XSDT"`, or `"APIC"`.
    char signature[4];
    /// @brief Total table size in bytes including this header.
    uint32_t length;
    /// @brief Table format revision number.
    uint8_t revision;
    /// @brief Byte checksum making the entire table sum to zero modulo `256`.
    uint8_t checksum;
    /// @brief Six-byte OEM identifier string.
    char oemId[6];
    /// @brief Eight-byte OEM table identifier string.
    char oemTableId[8];
    /// @brief OEM revision number.
    uint32_t oemRevision;
    /// @brief Vendor identifier of table compiler.
    uint32_t creatorId;
    /// @brief Revision of table compiler.
    uint32_t creatorRevision;
};

static_assert(sizeof(AcpiSdtHeader) == 36U, "AcpiSdtHeader must be 36 bytes");

/// @brief Packed ACPI MADT header preceding variable-length interrupt controller records.
/// @satisfies VICTORIOS-SMP-001-01
struct [[gnu::packed]] AcpiMadtHeader {
    /// @brief Standard 36-byte ACPI SDT header (`"APIC"`).
    AcpiSdtHeader sdt;
    /// @brief 32-bit physical address of each CPU Local `APIC` window.
    uint32_t lapicAddress;
    /// @brief MADT controller capability flags (`bit 0` indicates legacy 8259 dual controller presence).
    uint32_t flags;
};

static_assert(sizeof(AcpiMadtHeader) == 44U, "AcpiMadtHeader must be 44 bytes");

/// @brief Discovered hardware IOAPIC descriptor parsed from MADT.
/// @satisfies VICTORIOS-SMP-001-01
struct IoApicDesc {
    /// @brief Hardware IOAPIC controller identifier.
    uint8_t id { 0U };
    /// @brief Reserved alignment bytes.
    uint8_t reserved[3] {};
    /// @brief Base physical Memory-Mapped Input/Output (`MMIO`) address of the IOAPIC.
    uint64_t mmioAddress { 0ULL };
    /// @brief First Global System Interrupt (`GSI`) number handled by this IOAPIC.
    uint32_t gsiBase { 0U };
};

/// @brief Mapped ISA interrupt source override mapping ISA IRQ numbers to GSI pins.
/// @satisfies VICTORIOS-SMP-001-01
struct InterruptSourceOverride {
    /// @brief Source bus identifier (`0` denotes ISA).
    uint8_t busSource { 0U };
    /// @brief Source ISA IRQ number (`0..15`).
    uint8_t irqSource { 0U };
    /// @brief Polarity and trigger flags word defined by the MultiProcessor Specification (`MPS`).
    uint16_t flags { 0U };
    /// @brief Target Global System Interrupt (`GSI`) number.
    uint32_t gsi { 0U };
};

/// @brief Aggregated interrupt topology parsed from the ACPI MADT.
/// @satisfies VICTORIOS-SMP-001-01
struct MadtInfo {
    /// @brief Physical address of the Local `APIC` register block.
    uint64_t lapicAddress { 0ULL };
    /// @brief Parsed hardware IOAPIC controller descriptors.
    IoApicDesc ioApics[kMaxMadtIoApics] {};
    /// @brief Number of valid entries in `ioApics`.
    size_t ioApicCount { 0U };
    /// @brief Parsed Interrupt Source Override records.
    InterruptSourceOverride isos[kMaxMadtIsos] {};
    /// @brief Number of valid entries in `isos`.
    size_t isoCount { 0U };
    /// @brief Enabled CPU Local `APIC` identifiers.
    uint8_t cpuApicIds[kMaxMadtCpus] {};
    /// @brief Number of valid entries in `cpuApicIds`.
    size_t cpuCount { 0U };

    /// @brief Resolve an ISA IRQ line to its GSI number, polarity, and trigger mode.
    /// @param isaIrq Zero-based ISA IRQ line (`0..15`).
    /// @param outActiveLow Output set true when interrupt polarity is active-low.
    /// @param outLevelTriggered Output set true when trigger mode is level-sensitive.
    /// @return Resolved Global System Interrupt (`GSI`) number.
    uint32_t resolveIsaIrq(uint8_t isaIrq, bool& outActiveLow, bool& outLevelTriggered) const noexcept
    {
        outActiveLow      = false;
        outLevelTriggered = false;
        for (size_t i = 0U; i < isoCount; ++i) {
            if ((isos[i].busSource == 0U) && (isos[i].irqSource == isaIrq)) {
                const uint16_t polarity = static_cast<unsigned short>(isos[i].flags & 0x03U);
                const uint16_t trigger
                    = static_cast<unsigned short>((static_cast<unsigned int>(isos[i].flags) >> 2U) & 0x03U);
                outActiveLow      = (polarity == 0x03U);
                outLevelTriggered = (trigger == 0x03U);
                return isos[i].gsi;
            }
        }
        return static_cast<uint32_t>(isaIrq);
    }
};

/// @brief Concept-parameterized ACPI RSDP, RSDT/XSDT, and MADT table parser.
/// @tparam Mem Physical memory reader satisfying `PhysReadBackend`.
/// @satisfies VICTORIOS-SMP-001-01
template <PhysReadBackend Mem> class AcpiMadtParser {
public:
    /// @brief Locate and parse the ACPI MADT starting from physical RSDP address `rsdpPhys`.
    /// @param rsdpPhys Physical address of `AcpiRsdp` passed inside `BootInfo`.
    /// @param outInfo Output topology structure populated cleanly on success.
    /// @return True when valid RSDP, RSDT/XSDT, and MADT checksums and records parse cleanly.
    static bool parse(uint64_t rsdpPhys, MadtInfo& outInfo) noexcept
    {
        outInfo                    = MadtInfo {};
        const AcpiMadtHeader* madt = locateMadt(rsdpPhys);
        if (madt == nullptr)
            return false;

        outInfo.lapicAddress  = static_cast<uint64_t>(madt->lapicAddress);
        const auto* bytes     = static_cast<const uint8_t*>(static_cast<const void*>(madt));
        size_t offset         = sizeof(AcpiMadtHeader);
        const size_t totalLen = static_cast<size_t>(madt->sdt.length);

        while (offset + 2U <= totalLen) {
            const uint8_t recType = bytes[offset];
            const uint8_t recLen  = bytes[offset + 1U];
            if ((recLen < 2U) || (offset + recLen > totalLen))
                return false;
            parseMadtRecord(bytes + offset, recType, recLen, outInfo);
            offset += recLen;
        }
        return true;
    }

private:
    /// @brief Check whether an RSDP provides a valid ACPI 2.0+ XSDT pointer.
    /// @param rsdp Validated ACPI RSDP structure.
    /// @return True when XSDT revision, length, address, and extended checksum are valid.
    static bool hasValidXsdt(const AcpiRsdp& rsdp) noexcept
    {
        return (rsdp.revision >= 2U) && (rsdp.xsdtAddress != 0ULL) && (rsdp.length >= sizeof(AcpiRsdp))
            && (sumBytes(&rsdp, sizeof(AcpiRsdp)) == 0U);
    }

    /// @brief Validate RSDP and resolve the mapped ACPI MADT header pointer.
    /// @param rsdpPhys Physical address of AcpiRsdp.
    /// @return Pointer to validated AcpiMadtHeader, or nullptr on failure.
    static const AcpiMadtHeader* locateMadt(uint64_t rsdpPhys) noexcept
    {
        if (rsdpPhys == 0ULL)
            return nullptr;

        const auto* rsdp = static_cast<const AcpiRsdp*>(readChecked(rsdpPhys, kAcpiRsdpV1Len));
        if ((rsdp == nullptr) || !matchesSig(rsdp->signature, "RSD PTR ", kAcpiRsdpSigLen))
            return nullptr;
        if (sumBytes(rsdp, kAcpiRsdpV1Len) != 0U)
            return nullptr;

        const bool useV2  = (readChecked(rsdpPhys, sizeof(AcpiRsdp)) != nullptr) && hasValidXsdt(*rsdp);
        uint64_t madtPhys = useV2 ? findMadtInSdt(rsdp->xsdtAddress, true) : 0ULL;
        if ((madtPhys == 0ULL) && (rsdp->rsdtAddress != 0U))
            madtPhys = findMadtInSdt(static_cast<uint64_t>(rsdp->rsdtAddress), false);
        if (madtPhys == 0ULL)
            return nullptr;

        const auto* madt = static_cast<const AcpiMadtHeader*>(readChecked(madtPhys, sizeof(AcpiMadtHeader)));
        if ((madt == nullptr) || !validateSdtHeader(&madt->sdt, "APIC", sizeof(AcpiMadtHeader)))
            return nullptr;
        return (readChecked(madtPhys, madt->sdt.length) != nullptr) ? madt : nullptr;
    }

    /// @brief Validate one ACPI SDT header signature, length bounds, and checksum.
    /// @param sdt Pointer to the ACPI SDT header.
    /// @param expectedSig Four-byte expected ASCII signature.
    /// @param minLength Minimum required table byte length.
    /// @return True when signature, bounds, and checksum are valid.
    static bool validateSdtHeader(const AcpiSdtHeader* sdt, const char* expectedSig, size_t minLength) noexcept
    {
        if ((sdt == nullptr) || !matchesSig(sdt->signature, expectedSig, 4U))
            return false;
        if ((sdt->length < minLength) || (sdt->length > 65536U))
            return false;
        return sumBytes(sdt, sdt->length) == 0U;
    }

    /// @brief Append an enabled processor Local `APIC` record to MadtInfo.
    /// @param record Pointer to the start of the Local `APIC` record.
    /// @param recLen Byte length of the record.
    /// @param outInfo Topology structure updated in place.
    static void parseLocalApicRecord(const uint8_t* record, uint8_t recLen, MadtInfo& outInfo) noexcept
    {
        if ((recLen < 8U) || (outInfo.cpuCount >= kMaxMadtCpus))
            return;
        if ((readUnaligned32(record + 4U) & kMadtLocalApicEnabled) != 0U)
            outInfo.cpuApicIds[outInfo.cpuCount++] = record[3U];
    }

    /// @brief Append an IOAPIC controller record to MadtInfo.
    /// @param record Pointer to the start of the IOAPIC record.
    /// @param recLen Byte length of the record.
    /// @param outInfo Topology structure updated in place.
    static void parseIoApicRecord(const uint8_t* record, uint8_t recLen, MadtInfo& outInfo) noexcept
    {
        if ((recLen < 12U) || (outInfo.ioApicCount >= kMaxMadtIoApics))
            return;
        IoApicDesc& io = outInfo.ioApics[outInfo.ioApicCount++];
        io.id          = record[2U];
        io.mmioAddress = static_cast<uint64_t>(readUnaligned32(record + 4U));
        io.gsiBase     = readUnaligned32(record + 8U);
    }

    /// @brief Append an ISA Interrupt Source Override record to MadtInfo.
    /// @param record Pointer to the start of the ISO record.
    /// @param recLen Byte length of the record.
    /// @param outInfo Topology structure updated in place.
    static void parseIsoRecord(const uint8_t* record, uint8_t recLen, MadtInfo& outInfo) noexcept
    {
        if ((recLen < 10U) || (outInfo.isoCount >= kMaxMadtIsos))
            return;
        InterruptSourceOverride& iso = outInfo.isos[outInfo.isoCount++];
        iso.busSource                = record[2U];
        iso.irqSource                = record[3U];
        iso.gsi                      = readUnaligned32(record + 4U);

        iso.flags = static_cast<unsigned short>(static_cast<unsigned int>(static_cast<uint16_t>(record[8U]))
            | (static_cast<unsigned int>(static_cast<uint16_t>(record[9U])) << 8U));
    }

    /// @brief Decode one validated MADT sub-record into MadtInfo.
    /// @param record Pointer to the start of the MADT record.
    /// @param recType MADT entry type byte.
    /// @param recLen MADT entry byte length.
    /// @param outInfo Topology structure updated in place.
    static void parseMadtRecord(const uint8_t* record, uint8_t recType, uint8_t recLen, MadtInfo& outInfo) noexcept
    {
        switch (recType) {
        case kMadtEntryLocalApic:
            parseLocalApicRecord(record, recLen, outInfo);
            break;
        case kMadtEntryIoApic:
            parseIoApicRecord(record, recLen, outInfo);
            break;
        case kMadtEntryIso:
            parseIsoRecord(record, recLen, outInfo);
            break;
        case kMadtEntryLocalApicOverride:
            if (recLen >= 12U)
                outInfo.lapicAddress = readUnaligned64(record + 4U);
            break;
        default:
            break;
        }
    }
    /// @brief Compare `len` ASCII bytes against an expected table signature string.
    /// @param actual Pointer to table signature bytes.
    /// @param expected Null-terminated expected signature string.
    /// @param len Byte length to compare.
    /// @return True when all `len` bytes match identically.
    static bool matchesSig(const char* actual, const char* expected, size_t len) noexcept
    {
        for (size_t i = 0U; i < len; ++i) {
            if (actual[i] != expected[i])
                return false;
        }
        return true;
    }

    /// @brief Compute the modulo-256 byte sum over an ACPI byte buffer.
    /// @param data Pointer to table bytes.
    /// @param len Byte count to sum.
    /// @return Unsigned 8-bit sum modulo `256` (`0` indicates valid checksum).
    static uint8_t sumBytes(const void* data, size_t len) noexcept
    {
        const auto* bytes = static_cast<const uint8_t*>(data);
        uint8_t sum       = 0U;
        for (size_t i = 0U; i < len; ++i)
            sum = static_cast<uint8_t>(sum + bytes[i]);
        return sum;
    }

    /// @brief Read a little-endian 32-bit unsigned word from a byte buffer.
    /// @param ptr Pointer to at least four readable bytes.
    /// @return Decoded 32-bit unsigned integer.
    static uint32_t readUnaligned32(const uint8_t* ptr) noexcept
    {
        return static_cast<uint32_t>(ptr[0]) | (static_cast<uint32_t>(ptr[1]) << 8U)
            | (static_cast<uint32_t>(ptr[2]) << 16U) | (static_cast<uint32_t>(ptr[3]) << 24U);
    }

    /// @brief Read a little-endian 64-bit unsigned word from a byte buffer.
    /// @param ptr Pointer to at least eight readable bytes.
    /// @return Decoded 64-bit unsigned integer.
    static uint64_t readUnaligned64(const uint8_t* ptr) noexcept
    {
        return static_cast<uint64_t>(readUnaligned32(ptr)) | (static_cast<uint64_t>(readUnaligned32(ptr + 4U)) << 32U);
    }

    /// @brief Validate `[phys, phys + len)` when `Mem` exposes `readSpan`.
    /// @param phys Physical starting byte address.
    /// @param len Required contiguous byte length.
    /// @return Read-only virtual pointer, or nullptr on invalid range.
    static const void* readChecked(uint64_t phys, size_t len) noexcept
    {
        if ((phys == 0ULL) || (len == 0U) || ((phys + static_cast<uint64_t>(len)) < phys))
            return nullptr;
        if constexpr (requires { Mem::readSpan(phys, len); }) {
            return Mem::readSpan(phys, len);
        } else {
            return Mem::readPtr(phys);
        }
    }

    /// @brief Scan a validated RSDT or XSDT table to locate the physical MADT address.
    /// @param sdtPhys Physical base address of the root RSDT or XSDT.
    /// @param isXsdt True for 64-bit XSDT pointers, or false for 32-bit RSDT pointers.
    /// @return Physical address of the matching `"APIC"` table, or zero when absent.
    static uint64_t findMadtInSdt(uint64_t sdtPhys, bool isXsdt) noexcept
    {
        const auto* sdt = static_cast<const AcpiSdtHeader*>(readChecked(sdtPhys, sizeof(AcpiSdtHeader)));
        if (!validateSdtHeader(sdt, isXsdt ? "XSDT" : "RSDT", sizeof(AcpiSdtHeader)))
            return 0ULL;
        if (readChecked(sdtPhys, sdt->length) == nullptr)
            return 0ULL;

        const size_t entrySize    = isXsdt ? 8U : 4U;
        const size_t payloadBytes = static_cast<size_t>(sdt->length) - sizeof(AcpiSdtHeader);
        const size_t entryCount   = payloadBytes / entrySize;
        const auto* entries       = static_cast<const uint8_t*>(static_cast<const void*>(sdt)) + sizeof(AcpiSdtHeader);

        for (size_t i = 0U; i < entryCount; ++i) {
            const uint64_t childPhys = isXsdt ? readUnaligned64(entries + (i * 8U))
                                              : static_cast<uint64_t>(readUnaligned32(entries + (i * 4U)));
            if (childPhys == 0ULL)
                continue;
            const auto* child = static_cast<const AcpiSdtHeader*>(readChecked(childPhys, sizeof(AcpiSdtHeader)));
            if ((child != nullptr) && matchesSig(child->signature, "APIC", 4U))
                return childPhys;
        }
        return 0ULL;
    }
};

} // namespace victorios::hal
