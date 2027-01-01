#pragma once

#include "victorios/hal/AcpiMadt.hpp"
#include "victorios/hal/LocalApic.hpp"
#include "victorios/hal/Pci.hpp"
#include "victorios/mm/PageTable.hpp"
#include "victorios/types/Freestanding.hpp"

#include <stddef.h>
#include <stdint.h>

namespace victorios::hal {

/// @brief Maximum `MCFG` segment allocation entries retained by `AcpiMcfgParser`.
inline constexpr size_t kMaxMcfgSegments = 8U;

/// @brief Byte size of one PCIe Enhanced Configuration Access Mechanism (`ECAM`) function window (`4 kB`).
inline constexpr uint64_t kPcieEcamFuncSize = 4096ULL;

/// @brief Maximum capability list traversal hops before aborting a malformed PCIe chain.
inline constexpr uint8_t kPcieMaxCapHops = 48U;

/// @brief Starting byte offset of the PCIe extended configuration capability list.
/// @satisfies VICTORIOS-HAL-PCIE-001-04
inline constexpr uint16_t kPcieExtCapBase = 0x100U;

/// @brief Extended capability identifier for Advanced Error Reporting (`AER`).
/// @satisfies VICTORIOS-HAL-PCIE-001-04
inline constexpr uint16_t kPcieExtCapIdAer = 0x0001U;

/// @brief Maximum extended capability traversal hops before aborting a malformed chain.
/// @satisfies VICTORIOS-HAL-PCIE-001-04
inline constexpr uint8_t kPcieMaxExtCapHops = 64U;

/// @brief Standard `PCI` capability identifier for Message Signalled Interrupts (`MSI`).
inline constexpr uint8_t kPcieCapIdMsi = 0x05U;

/// @brief Standard `PCI` capability identifier for PCI Express (`PCIe`) extended features.
inline constexpr uint8_t kPcieCapIdExpress = 0x10U;

/// @brief Standard `PCI` capability identifier for Extended Message Signalled Interrupts (`MSI-X`).
inline constexpr uint8_t kPcieCapIdMsix = 0x11U;

/// @brief `PCI` configuration offset for Command and Status registers.
inline constexpr uint16_t kPcieRegCommandStatus = 0x04U;

/// @brief `PCI` configuration offset for the standard Capabilities Pointer register.
inline constexpr uint16_t kPcieRegCapPtr = 0x34U;

/// @brief `PCI` status register bit indicating presence of a Capabilities List.
inline constexpr uint16_t kPcieStatusCapList = static_cast<unsigned short>(1U << 4U);

/// @brief Fixed base physical address targeted by x86_64 Local `APIC` `MSI` write cycles.
inline constexpr uint64_t kLapicMsiBaseAddr = 0xFEE00000ULL;

/// @brief `MSI-X` Message Control bit enabling `MSI-X` vector delivery.
inline constexpr uint16_t kMsixCtrlEnable = static_cast<unsigned short>(1U << 15U);

/// @brief `MSI-X` Message Control bit masking all vectors across the function.
inline constexpr uint16_t kMsixCtrlFunctionMask = static_cast<unsigned short>(1U << 14U);

/// @brief `MSI-X` table Vector Control bit masking one individual vector entry.
inline constexpr uint32_t kMsixVectorCtrlMask = 1U << 0U;

/// @brief Packed `ACPI` `MCFG` segment allocation descriptor (`16` bytes).
/// @satisfies VICTORIOS-HAL-PCIE-001-01
struct [[gnu::packed]] AcpiMcfgEntry {
    /// @brief Base physical address of the enhanced configuration space window.
    uint64_t baseAddress;
    /// @brief PCIe segment group identifier.
    uint16_t segmentGroup;
    /// @brief First `PCI` bus number covered by this allocation.
    uint8_t startBus;
    /// @brief Last `PCI` bus number covered by this allocation.
    uint8_t endBus;
    /// @brief Reserved hardware field.
    uint32_t reserved;
};

static_assert(sizeof(AcpiMcfgEntry) == 16U, "AcpiMcfgEntry must be 16 bytes");

/// @brief Packed `ACPI` `MCFG` table header preceding allocation records (`44` bytes).
/// @satisfies VICTORIOS-HAL-PCIE-001-01
struct [[gnu::packed]] AcpiMcfgHeader {
    /// @brief Standard 36-byte `ACPI` `SDT` header (`"MCFG"`).
    AcpiSdtHeader sdt;
    /// @brief Reserved eight-byte field specified by PCI Firmware.
    uint64_t reserved;
};

static_assert(sizeof(AcpiMcfgHeader) == 44U, "AcpiMcfgHeader must be 44 bytes");

/// @brief Parsed PCIe `MCFG` segment allocation entry.
/// @satisfies VICTORIOS-HAL-PCIE-001-01
struct McfgSegment {
    /// @brief Page-aligned physical base address of the `ECAM` window.
    uint64_t baseAddress { 0ULL };
    /// @brief PCIe segment group number.
    uint16_t segmentGroup { 0U };
    /// @brief Inclusive start bus number `[0..255]`.
    uint8_t startBus { 0U };
    /// @brief Inclusive end bus number `[startBus..255]`.
    uint8_t endBus { 0U };
};

/// @brief Parsed `ACPI` `MCFG` summary containing bounded segment allocations.
/// @satisfies VICTORIOS-HAL-PCIE-001-01
struct McfgInfo {
    /// @brief Validated `ECAM` segment allocation descriptors.
    McfgSegment segments[kMaxMcfgSegments] {};
    /// @brief Number of populated entries in `segments`.
    size_t segmentCount { 0U };
};

/// @brief Read-only `ACPI` `MCFG` table parser locating PCIe `ECAM` segment windows.
/// @tparam PhysRead Backend providing `readPtr(uint64_t phys)`.
/// @satisfies VICTORIOS-HAL-PCIE-001-01
template <PhysReadBackend PhysRead> class AcpiMcfgParser {
public:
    /// @brief Parse and validate the `ACPI` `MCFG` table starting from `rsdpPhys`.
    /// @param rsdpPhys Physical address of the firmware `ACPI` `RSDP`.
    /// @param outInfo Destination summary structure cleared before population.
    /// @return True when a valid `MCFG` table with at least one segment is parsed.
    static bool parse(uint64_t rsdpPhys, McfgInfo& outInfo) noexcept
    {
        outInfo = McfgInfo {};
        if (rsdpPhys == 0ULL)
            return false;
        const auto* rsdp = static_cast<const AcpiRsdp*>(readChecked(rsdpPhys, kAcpiRsdpV1Len));
        if ((rsdp == nullptr) || !isValidRsdp(rsdp))
            return false;
        const uint64_t mcfgPhys = locateMcfgTable(rsdp);
        if (mcfgPhys == 0ULL)
            return false;
        const auto* mcfgHdr = static_cast<const AcpiMcfgHeader*>(readChecked(mcfgPhys, sizeof(AcpiMcfgHeader)));
        if ((mcfgHdr == nullptr) || !hasSignature(mcfgHdr->sdt.signature, "MCFG"))
            return false;
        if (readChecked(mcfgPhys, mcfgHdr->sdt.length) == nullptr)
            return false;
        return decodeMcfgBody(mcfgHdr, outInfo);
    }

private:
    /// @brief Compare a four-byte `ACPI` signature against an ASCII literal.
    /// @param sig Four-byte signature field inside `AcpiSdtHeader`.
    /// @param expected Null-terminated four-character ASCII literal.
    /// @return True when all four bytes match.
    static bool hasSignature(const char sig[4], const char* expected) noexcept
    {
        return (sig[0] == expected[0]) && (sig[1] == expected[1]) && (sig[2] == expected[2]) && (sig[3] == expected[3]);
    }

    /// @brief Validate an `ACPI` modulo-256 byte checksum.
    /// @param data Pointer to contiguous table bytes.
    /// @param length Total table length in bytes.
    /// @return True when the byte sum modulo `256` equals zero.
    static bool verifyChecksum(const uint8_t* data, size_t length) noexcept
    {
        uint8_t sum = 0U;
        for (size_t i = 0U; i < length; ++i)
            sum = static_cast<uint8_t>(sum + data[i]);
        return sum == 0U;
    }

    /// @brief Verify `RSDP` signature and v1/v2 checksum bytes.
    /// @param rsdp Candidate `ACPI` `RSDP` pointer.
    /// @return True when the `RSDP` structure is valid.
    static bool isValidRsdp(const AcpiRsdp* rsdp) noexcept
    {
        constexpr char kSig[8] = { 'R', 'S', 'D', ' ', 'P', 'T', 'R', ' ' };
        for (size_t i = 0U; i < kAcpiRsdpSigLen; ++i) {
            if (rsdp->signature[i] != kSig[i])
                return false;
        }
        const auto* bytes = static_cast<const uint8_t*>(static_cast<const void*>(rsdp));
        if (!verifyChecksum(bytes, kAcpiRsdpV1Len))
            return false;
        if (rsdp->revision >= 2U) {
            if ((rsdp->length < sizeof(AcpiRsdp)) || (rsdp->length > 4096U))
                return false;
            return verifyChecksum(bytes, rsdp->length);
        }
        return true;
    }

    /// @brief Walk `XSDT` or `RSDT` entries to locate the `"MCFG"` table physical address.
    /// @brief Validate `[phys, phys + len)` when `PhysRead` exposes `readSpan`.
    /// @param phys Physical starting byte address.
    /// @param len Required contiguous byte length.
    /// @return Read-only virtual pointer, or nullptr on invalid range.
    static const void* readChecked(uint64_t phys, size_t len) noexcept
    {
        if ((phys == 0ULL) || (len == 0U) || ((phys + static_cast<uint64_t>(len)) < phys))
            return nullptr;
        if constexpr (requires { PhysRead::readSpan(phys, len); }) {
            return PhysRead::readSpan(phys, len);
        } else {
            return PhysRead::readPtr(phys);
        }
    }

    /// @param rsdp Validated `ACPI` `RSDP` pointer.
    /// @return Physical address of `"MCFG"`, or zero when absent or malformed.
    static uint64_t locateMcfgTable(const AcpiRsdp* rsdp) noexcept
    {
        const bool useXsdt    = (rsdp->revision >= 2U) && (rsdp->xsdtAddress != 0ULL);
        const uint64_t tblPtr = useXsdt ? rsdp->xsdtAddress : static_cast<uint64_t>(rsdp->rsdtAddress);
        if (tblPtr == 0ULL)
            return 0ULL;
        const auto* sdt = static_cast<const AcpiSdtHeader*>(readChecked(tblPtr, sizeof(AcpiSdtHeader)));
        if ((sdt == nullptr) || (sdt->length < sizeof(AcpiSdtHeader)) || (sdt->length > 65536U))
            return 0ULL;
        if (readChecked(tblPtr, sdt->length) == nullptr)
            return 0ULL;
        const auto* raw = static_cast<const uint8_t*>(static_cast<const void*>(sdt));
        if (!verifyChecksum(raw, sdt->length))
            return 0ULL;
        const size_t entrySize  = useXsdt ? 8U : 4U;
        const size_t bodyBytes  = static_cast<size_t>(sdt->length) - sizeof(AcpiSdtHeader);
        const size_t entryCount = bodyBytes / entrySize;
        for (size_t i = 0U; (i < entryCount) && (i < 256U); ++i) {
            const uint64_t cand = readTableAddress(raw + sizeof(AcpiSdtHeader) + (i * entrySize), useXsdt);
            if (cand == 0ULL)
                continue;
            const auto* entryHdr = static_cast<const AcpiSdtHeader*>(readChecked(cand, sizeof(AcpiSdtHeader)));
            if ((entryHdr != nullptr) && hasSignature(entryHdr->signature, "MCFG"))
                return cand;
        }
        return 0ULL;
    }

    /// @brief Decode one 32-bit `RSDT` or 64-bit `XSDT` pointer in little-endian order.
    /// @param ptr Pointer to raw entry bytes.
    /// @param is64Bit True for an 8-byte `XSDT` entry, false for a 4-byte `RSDT` entry.
    /// @return Decoded physical table address.
    static uint64_t readTableAddress(const uint8_t* ptr, bool is64Bit) noexcept
    {
        uint64_t addr  = 0ULL;
        const size_t n = is64Bit ? 8U : 4U;
        for (size_t b = 0U; b < n; ++b)
            addr |= static_cast<uint64_t>(ptr[b]) << (b * 8U);
        return addr;
    }

    /// @brief Validate the `MCFG` body length, checksum, and segment records.
    /// @param mcfgHdr Pointer to validated `"MCFG"` header.
    /// @param outInfo Output segment summary.
    /// @return True when at least one valid segment record is stored.
    static bool decodeMcfgBody(const AcpiMcfgHeader* mcfgHdr, McfgInfo& outInfo) noexcept
    {
        const uint32_t totalLen = mcfgHdr->sdt.length;
        if ((totalLen < sizeof(AcpiMcfgHeader)) || (totalLen > 65536U))
            return false;
        const size_t bodyBytes = static_cast<size_t>(totalLen) - sizeof(AcpiMcfgHeader);
        if ((bodyBytes == 0U) || ((bodyBytes % sizeof(AcpiMcfgEntry)) != 0U))
            return false;
        const auto* raw = static_cast<const uint8_t*>(static_cast<const void*>(mcfgHdr));
        if (!verifyChecksum(raw, totalLen))
            return false;
        const size_t count = bodyBytes / sizeof(AcpiMcfgEntry);
        for (size_t i = 0U; (i < count) && (outInfo.segmentCount < kMaxMcfgSegments); ++i) {
            const uint8_t* entryRaw = raw + sizeof(AcpiMcfgHeader) + (i * sizeof(AcpiMcfgEntry));
            McfgSegment seg {};
            seg.baseAddress  = readTableAddress(entryRaw, true);
            seg.segmentGroup = static_cast<uint16_t>(
                static_cast<uint32_t>(entryRaw[8]) | (static_cast<uint32_t>(entryRaw[9]) << 8U));
            seg.startBus = entryRaw[10];
            seg.endBus   = entryRaw[11];
            if ((seg.baseAddress == 0ULL) || ((seg.baseAddress & 0xFFFULL) != 0ULL) || (seg.startBus > seg.endBus))
                return false;
            outInfo.segments[outInfo.segmentCount++] = seg;
        }
        return outInfo.segmentCount > 0U;
    }
};

/// @brief Complete PCIe Bus/Device/Function (`BDF`) address tuple.
/// @satisfies VICTORIOS-HAL-PCIE-001-02
struct PciBdf {
    /// @brief PCIe segment group identifier.
    uint16_t segment { 0U };
    /// @brief `PCI` bus number `[0..255]`.
    uint8_t bus { 0U };
    /// @brief `PCI` device slot `[0..31]`.
    uint8_t device { 0U };
    /// @brief `PCI` function number `[0..7]`.
    uint8_t function { 0U };

    /// @brief Verify device slot and function index bounds.
    /// @return True when `device < 32` and `function < 8`.
    constexpr bool isValid() const noexcept
    {
        return (device < 32U) && (function < 8U);
    }
};

/// @brief Concept-parameterized PCIe `ECAM` accessor with cycle-safe capability traversal.
/// @tparam Mmio 32-bit `MMIO` transport satisfying `MmioDevice`.
/// @satisfies VICTORIOS-HAL-PCIE-001-02
template <MmioDevice Mmio> class PcieEcamSpace {
public:
    /// @brief Compute a validated byte offset inside an `ECAM` segment window.
    /// @param seg Parsed `MCFG` segment allocation.
    /// @param bdf Target PCIe `BDF` coordinate.
    /// @param regOffset 4-byte aligned offset inside the `4 kB` function space.
    /// @param outOffset Receives the validated offset relative to `seg.baseAddress`.
    /// @return True when the `BDF` and register offset lie inside `seg`.
    static constexpr bool computeOffset(
        const McfgSegment& seg, const PciBdf& bdf, uint16_t regOffset, uint64_t& outOffset) noexcept
    {
        outOffset = 0ULL;
        if (!bdf.isValid() || (bdf.segment != seg.segmentGroup))
            return false;
        if ((bdf.bus < seg.startBus) || (bdf.bus > seg.endBus))
            return false;
        if ((regOffset > 4092U) || ((regOffset & 0x3U) != 0U))
            return false;
        const uint64_t relBus = static_cast<uint64_t>(bdf.bus - seg.startBus);
        outOffset             = (relBus << 20U) | (static_cast<uint64_t>(bdf.device) << 15U)
            | (static_cast<uint64_t>(bdf.function) << 12U) | static_cast<uint64_t>(regOffset);
        return true;
    }

    /// @brief Read one 32-bit doubleword from PCIe `ECAM` configuration space.
    /// @param seg Parsed `MCFG` segment descriptor.
    /// @param ecamVirtBase Mapped virtual base address of `seg`.
    /// @param bdf Target PCIe `BDF` coordinate.
    /// @param regOffset 4-byte aligned configuration offset `[0..4092]`.
    /// @param outValue Receives the read 32-bit register word.
    /// @return True when bounds check passes and the read completes.
    static bool readConfig32(const McfgSegment& seg, uintptr_t ecamVirtBase, const PciBdf& bdf, uint16_t regOffset,
        uint32_t& outValue) noexcept
    {
        uint64_t offset = 0ULL;
        if ((ecamVirtBase == 0U) || !computeOffset(seg, bdf, regOffset, offset))
            return false;
        outValue = Mmio::read32(ecamVirtBase, static_cast<uint32_t>(offset));
        return true;
    }

    /// @brief Write one 32-bit doubleword into PCIe `ECAM` configuration space.
    /// @param seg Parsed `MCFG` segment descriptor.
    /// @param ecamVirtBase Mapped virtual base address of `seg`.
    /// @param bdf Target PCIe `BDF` coordinate.
    /// @param regOffset 4-byte aligned configuration offset `[0..4092]`.
    /// @param value 32-bit configuration value to write.
    /// @return True when bounds check passes and the write completes.
    static bool writeConfig32(
        const McfgSegment& seg, uintptr_t ecamVirtBase, const PciBdf& bdf, uint16_t regOffset, uint32_t value) noexcept
    {
        uint64_t offset = 0ULL;
        if ((ecamVirtBase == 0U) || !computeOffset(seg, bdf, regOffset, offset))
            return false;
        Mmio::write32(ecamVirtBase, static_cast<uint32_t>(offset), value);
        return true;
    }

    /// @brief Walk the standard PCIe capability list safely and locate `capId`.
    /// @param seg Parsed `MCFG` segment descriptor.
    /// @param ecamVirtBase Mapped virtual base address of `seg`.
    /// @param bdf Target PCIe `BDF` coordinate.
    /// @param capId Target capability identifier byte (for example `0x05` or `0x11`).
    /// @param outOffset Receives the aligned byte offset of the matched capability.
    /// @return True when `capId` is found without malformed pointers or cycles.
    static bool findCapability(
        const McfgSegment& seg, uintptr_t ecamVirtBase, const PciBdf& bdf, uint8_t capId, uint8_t& outOffset) noexcept
    {
        outOffset          = 0U;
        uint32_t cmdStatus = 0U;
        if (!readConfig32(seg, ecamVirtBase, bdf, kPcieRegCommandStatus, cmdStatus))
            return false;
        const uint32_t status = cmdStatus >> 16U;
        if ((status & static_cast<uint32_t>(kPcieStatusCapList)) == 0U)
            return false;
        uint32_t capWord = 0U;
        if (!readConfig32(seg, ecamVirtBase, bdf, kPcieRegCapPtr, capWord))
            return false;
        uint8_t ptr = static_cast<uint8_t>(capWord & 0xFCU);
        bool visited[64] {};
        for (uint8_t hop = 0U; (hop < kPcieMaxCapHops) && (ptr >= 0x40U); ++hop) {
            const uint8_t slot = static_cast<uint8_t>(static_cast<unsigned int>(ptr) >> 2U);
            if (visited[slot])
                return false;
            visited[slot] = true;
            uint32_t hdr  = 0U;
            if (!readConfig32(seg, ecamVirtBase, bdf, ptr, hdr))
                return false;
            if (static_cast<uint8_t>(hdr & 0xFFU) == capId) {
                outOffset = ptr;
                return true;
            }
            ptr = static_cast<uint8_t>((hdr >> 8U) & 0xFCU);
        }
        return false;
    }

    /// @brief Walk the PCIe extended capability list (`0x100..0xFFC`) safely to locate `extCapId`.
    /// @param seg Parsed `MCFG` segment descriptor.
    /// @param ecamVirtBase Mapped virtual base address of `seg`.
    /// @param bdf Target PCIe `BDF` coordinate.
    /// @param extCapId Sixteen-bit extended capability identifier (for example `0x0001` for `AER`).
    /// @param outOffset Receives the aligned offset in `[0x100..0xFFC]`.
    /// @return True when `extCapId` is found without cycles or invalid pointers.
    /// @satisfies VICTORIOS-HAL-PCIE-001-04
    static bool findExtendedCapability(const McfgSegment& seg, uintptr_t ecamVirtBase, const PciBdf& bdf,
        uint16_t extCapId, uint16_t& outOffset) noexcept
    {
        outOffset    = 0U;
        uint16_t ptr = kPcieExtCapBase;
        uint16_t seen[kPcieMaxExtCapHops] {};
        uint8_t seenCount = 0U;
        for (uint8_t hop = 0U; hop < kPcieMaxExtCapHops; ++hop) {
            if ((ptr < kPcieExtCapBase) || (ptr > 0x0FFCU) || ((ptr & 0x3U) != 0U))
                return false;
            for (uint8_t s = 0U; s < seenCount; ++s) {
                if (seen[s] == ptr)
                    return false;
            }
            seen[seenCount++] = ptr;
            uint32_t hdr      = 0U;
            if (!readConfig32(seg, ecamVirtBase, bdf, ptr, hdr) || (hdr == 0U) || (hdr == 0xFFFFFFFFU))
                return false;
            if (static_cast<uint16_t>(hdr & 0xFFFFU) == extCapId) {
                outOffset = ptr;
                return true;
            }
            ptr = static_cast<uint16_t>((hdr >> 20U) & 0x0FFCU);
        }
        return false;
    }
};

/// @brief Captured snapshot of PCIe Advanced Error Reporting (`AER`) registers.
/// @satisfies VICTORIOS-HAL-PCIE-001-04
struct AerSnapshot {
    /// @brief Extended capability offset inside `ECAM` space.
    uint16_t capOffset { 0U };
    /// @brief Uncorrectable error status register (`+0x04`).
    uint32_t uncorrStatus { 0U };
    /// @brief Uncorrectable error severity register (`+0x0C`).
    uint32_t uncorrSeverity { 0U };
    /// @brief Correctable error status register (`+0x10`).
    uint32_t corrStatus { 0U };
    /// @brief Root port error status register (`+0x30`, when `includeRootStatus` is set).
    uint32_t rootErrStatus { 0U };
    /// @brief Error source identification register (`+0x34`, when `includeRootStatus` is set).
    uint32_t errSrcId { 0U };
    /// @brief First error pointer decoded from `AECC` bits `[4:0]` (`+0x18`).
    uint8_t firstErrorPtr { 0U };
    /// @brief True when the snapshot was read successfully.
    bool valid { false };
};

/// @brief Reader and `R/W1C` clearer for PCIe `AER` extended capability registers.
/// @satisfies VICTORIOS-HAL-PCIE-001-04
class PcieAerInspector final {
public:
    /// @brief Return true when `bdf` exposes a PCIe Root Port (`4`) or `RCEC` (`10`) capability.
    /// @tparam Mmio 32-bit `MMIO` transport satisfying `MmioDevice`.
    /// @param seg Parsed `MCFG` segment descriptor.
    /// @param ecamVirtBase Mapped virtual base address of `seg`.
    /// @param bdf Target PCIe `BDF` coordinate.
    /// @return True when Root Error Status (`+0x30`) and Error Source ID (`+0x34`) exist.
    template <MmioDevice Mmio>
    static bool isRootPortOrRcec(const McfgSegment& seg, uintptr_t ecamVirtBase, const PciBdf& bdf) noexcept
    {
        using Ecam     = PcieEcamSpace<Mmio>;
        uint8_t capOff = 0U;
        if (!Ecam::findCapability(seg, ecamVirtBase, bdf, 0x10U, capOff))
            return false;
        uint32_t capHdr = 0U;
        if (!Ecam::readConfig32(seg, ecamVirtBase, bdf, capOff, capHdr))
            return false;
        const uint32_t portType = (capHdr >> 20U) & 0x0FU;
        return (portType == 4U) || (portType == 10U);
    }

    /// @brief Read `AER` error status, severity, and first-error pointer for one `BDF`.
    /// @tparam Mmio 32-bit `MMIO` transport satisfying `MmioDevice`.
    /// @param seg Parsed `MCFG` segment descriptor.
    /// @param ecamVirtBase Mapped virtual base address of `seg`.
    /// @param bdf Target PCIe `BDF` coordinate.
    /// @param aerOffset Validated `AER` extended capability offset (`>= 0x100`).
    /// @param outSnap Receives the decoded `AER` register snapshot.
    /// @return True when all reads lie inside `[0x100..0xFFC]` and complete.
    template <MmioDevice Mmio>
    static bool readSnapshot(const McfgSegment& seg, uintptr_t ecamVirtBase, const PciBdf& bdf, uint16_t aerOffset,
        AerSnapshot& outSnap) noexcept
    {
        outSnap.capOffset      = 0U;
        outSnap.uncorrStatus   = 0U;
        outSnap.uncorrSeverity = 0U;
        outSnap.corrStatus     = 0U;
        outSnap.rootErrStatus  = 0U;
        outSnap.errSrcId       = 0U;
        outSnap.firstErrorPtr  = 0U;
        outSnap.valid          = false;
        const bool isRoot      = isRootPortOrRcec<Mmio>(seg, ecamVirtBase, bdf);
        const uint16_t maxOff
            = isRoot ? static_cast<uint16_t>(0x0FFCU - 0x34U) : static_cast<uint16_t>(0x1000U - 0x2CU);
        if ((aerOffset < kPcieExtCapBase) || ((aerOffset & 0x3U) != 0U) || (aerOffset > maxOff))
            return false;
        using Ecam    = PcieEcamSpace<Mmio>;
        uint32_t aecc = 0U;
        if (!Ecam::readConfig32(seg, ecamVirtBase, bdf, static_cast<uint16_t>(aerOffset + 0x04U), outSnap.uncorrStatus)
            || !Ecam::readConfig32(
                seg, ecamVirtBase, bdf, static_cast<uint16_t>(aerOffset + 0x0CU), outSnap.uncorrSeverity)
            || !Ecam::readConfig32(seg, ecamVirtBase, bdf, static_cast<uint16_t>(aerOffset + 0x10U), outSnap.corrStatus)
            || !Ecam::readConfig32(seg, ecamVirtBase, bdf, static_cast<uint16_t>(aerOffset + 0x18U), aecc)) {
            return false;
        }
        if (isRoot
            && (!Ecam::readConfig32(
                    seg, ecamVirtBase, bdf, static_cast<uint16_t>(aerOffset + 0x30U), outSnap.rootErrStatus)
                || !Ecam::readConfig32(
                    seg, ecamVirtBase, bdf, static_cast<uint16_t>(aerOffset + 0x34U), outSnap.errSrcId))) {
            return false;
        }
        outSnap.capOffset     = aerOffset;
        outSnap.firstErrorPtr = static_cast<uint8_t>(aecc & 0x1FU);
        outSnap.valid         = true;
        return true;
    }

    /// @brief Clear latched `AER` status bits using write-one-to-clear (`R/W1C`) writes.
    /// @tparam Mmio 32-bit `MMIO` transport satisfying `MmioDevice`.
    /// @param seg Parsed `MCFG` segment descriptor.
    /// @param ecamVirtBase Mapped virtual base address of `seg`.
    /// @param bdf Target PCIe `BDF` coordinate.
    /// @param snap Valid snapshot previously returned by `readSnapshot()`.
    /// @return True when all non-zero status bits were cleared.
    template <MmioDevice Mmio>
    static bool clearErrors(
        const McfgSegment& seg, uintptr_t ecamVirtBase, const PciBdf& bdf, const AerSnapshot& snap) noexcept
    {
        if (!snap.valid || (snap.capOffset < kPcieExtCapBase) || (snap.capOffset > (0x0FFCU - 0x34U)))
            return false;
        using Ecam = PcieEcamSpace<Mmio>;
        if ((snap.uncorrStatus != 0U)
            && !Ecam::writeConfig32(
                seg, ecamVirtBase, bdf, static_cast<uint16_t>(snap.capOffset + 0x04U), snap.uncorrStatus))
            return false;
        if ((snap.corrStatus != 0U)
            && !Ecam::writeConfig32(
                seg, ecamVirtBase, bdf, static_cast<uint16_t>(snap.capOffset + 0x10U), snap.corrStatus))
            return false;
        if ((snap.rootErrStatus != 0U)
            && !Ecam::writeConfig32(
                seg, ecamVirtBase, bdf, static_cast<uint16_t>(snap.capOffset + 0x30U), snap.rootErrStatus))
            return false;
        return true;
    }
};

/// @brief Encoded x86_64 Local `APIC` `MSI`/`MSI-X` message address and data pair.
/// @satisfies VICTORIOS-HAL-PCIE-001-03
struct MsiMessage {
    /// @brief 64-bit target physical address (base `0xFEE00000`).
    uint64_t address { 0ULL };
    /// @brief 32-bit interrupt delivery and vector payload word.
    uint32_t data { 0U };
};

/// @brief Decoded `MSI-X` capability table geometry.
/// @satisfies VICTORIOS-HAL-PCIE-001-03
struct MsixCapInfo {
    /// @brief Number of interrupt vectors exposed by the `MSI-X` table (`1..2048`).
    uint16_t tableSize { 0U };
    /// @brief `BAR` index `[0..5]` hosting the `MSI-X` table.
    uint8_t tableBir { 0U };
    /// @brief `BAR` index `[0..5]` hosting the Pending Bit Array.
    uint8_t pbaBir { 0U };
    /// @brief 8-byte aligned byte offset of the `MSI-X` table within `tableBir`.
    uint32_t tableOffset { 0U };
    /// @brief 8-byte aligned byte offset of the Pending Bit Array within `pbaBir`.
    uint32_t pbaOffset { 0U };
};

/// @brief Encoder and safe masked-first programmer for x86_64 `MSI` and `MSI-X` descriptors.
/// @satisfies VICTORIOS-HAL-PCIE-001-03
class PcieMsiEncoder final {
public:
    /// @brief Encode a Local `APIC` physical-mode `MSI` message targeting `destApicId` and `vector`.
    /// @param destApicId 8-bit target Local `APIC` identifier.
    /// @param vector Interrupt vector in `[32..254]`.
    /// @param levelTriggered True for level-triggered delivery, false for edge-triggered.
    /// @param assertHigh True to assert level-triggered interrupts high.
    /// @param outMsg Receives the encoded address and data pair.
    /// @return True when `vector` lies within the valid device vector range.
    static constexpr bool encodeLapicMsi(
        uint8_t destApicId, uint8_t vector, bool levelTriggered, bool assertHigh, MsiMessage& outMsg) noexcept
    {
        outMsg = MsiMessage {};
        if ((vector < 32U) || (vector > 254U))
            return false;
        outMsg.address = kLapicMsiBaseAddr | (static_cast<uint64_t>(destApicId) << 12U);
        uint32_t data  = static_cast<uint32_t>(vector);
        if (levelTriggered)
            data |= (1U << 15U);
        if (assertHigh)
            data |= (1U << 14U);
        outMsg.data = data;
        return true;
    }

    /// @brief Decode `MSI-X` capability registers into validated table and Pending Bit Array offsets.
    /// @param msgControl 16-bit `MSI-X` Message Control register.
    /// @param tableOffsetReg 32-bit `MSI-X` Table Offset and `BAR` indicator register.
    /// @param pbaOffsetReg 32-bit `MSI-X` Pending Bit Array offset and `BAR` indicator register.
    /// @param outInfo Receives the validated `MSI-X` geometry.
    /// @return True when both `BAR` indices are in `[0..5]`.
    static constexpr bool decodeMsixCap(
        uint16_t msgControl, uint32_t tableOffsetReg, uint32_t pbaOffsetReg, MsixCapInfo& outInfo) noexcept
    {
        outInfo                = MsixCapInfo {};
        const uint8_t tableBir = static_cast<uint8_t>(tableOffsetReg & 0x7U);
        const uint8_t pbaBir   = static_cast<uint8_t>(pbaOffsetReg & 0x7U);
        if ((tableBir > 5U) || (pbaBir > 5U))
            return false;
        outInfo.tableSize   = static_cast<uint16_t>((msgControl & 0x07FFU) + 1U);
        outInfo.tableBir    = tableBir;
        outInfo.pbaBir      = pbaBir;
        outInfo.tableOffset = tableOffsetReg & ~0x7U;
        outInfo.pbaOffset   = pbaOffsetReg & ~0x7U;
        return true;
    }

    /// @brief Programme one `MSI-X` table entry while keeping the entry masked during updates.
    /// @tparam Mmio 32-bit `MMIO` transport satisfying `MmioDevice`.
    /// @param tableVirtBase Mapped virtual base address of the `MSI-X` table.
    /// @param entryIndex Zero-based entry index strictly below `tableSize`.
    /// @param tableSize Total entries in the `MSI-X` table.
    /// @param msg Validated `MSI` message targeting a Local `APIC` vector.
    /// @return True when the entry is safely masked and programmed.
    template <MmioDevice Mmio>
    static bool programMsixEntryMasked(
        uintptr_t tableVirtBase, uint16_t entryIndex, uint16_t tableSize, const MsiMessage& msg) noexcept
    {
        if ((tableVirtBase == 0U) || (entryIndex >= tableSize))
            return false;
        if ((msg.address & 0xFFF00000ULL) != kLapicMsiBaseAddr)
            return false;
        const uint32_t base = static_cast<uint32_t>(entryIndex) * 16U;
        Mmio::write32(tableVirtBase, base + 12U, kMsixVectorCtrlMask);
        Mmio::write32(tableVirtBase, base + 0U, static_cast<uint32_t>(msg.address & 0xFFFFFFFFULL));
        Mmio::write32(tableVirtBase, base + 4U, static_cast<uint32_t>(msg.address >> 32U));
        Mmio::write32(tableVirtBase, base + 8U, msg.data);
        return true;
    }

    /// @brief Walk a standard `PCI` capability list via legacy config I/O and locate `capId`.
    /// @tparam PciIo 32-bit `PCI` configuration transport satisfying `PortIo32Device`.
    /// @param bdf Target `PCI` `BDF` coordinate.
    /// @param capId Standard capability identifier byte (for example `kPcieCapIdMsi`).
    /// @param outOffset Receives the aligned byte offset in `[0x40..0xFC]`.
    /// @return True when `capId` is located without cycles or malformed pointers.
    /// @satisfies VICTORIOS-HAL-PCIE-001-05
    template <PortIo32Device PciIo>
    static bool findPciCapability(const PciBdf& bdf, uint8_t capId, uint8_t& outOffset) noexcept
    {
        outOffset = 0U;
        if (!bdf.isValid())
            return false;
        using Pci          = PciConfigSpace<PciIo>;
        const uint32_t ids = Pci::readConfig32(bdf.bus, bdf.device, bdf.function, kPciRegVendorDevice);
        if (static_cast<uint16_t>(ids & 0xFFFFU) == 0xFFFFU)
            return false;
        const uint32_t cmdSts = Pci::readConfig32(bdf.bus, bdf.device, bdf.function, kPcieRegCommandStatus);
        if (((cmdSts >> 16U) & static_cast<uint32_t>(kPcieStatusCapList)) == 0U)
            return false;
        uint8_t ptr
            = static_cast<uint8_t>(Pci::readConfig32(bdf.bus, bdf.device, bdf.function, kPcieRegCapPtr) & 0xFCU);
        bool visited[64] {};
        for (uint8_t hop = 0U; (hop < kPcieMaxCapHops) && (ptr >= 0x40U); ++hop) {
            const uint8_t slot = static_cast<uint8_t>(static_cast<unsigned int>(ptr) >> 2U);
            if (visited[slot])
                return false;
            visited[slot]      = true;
            const uint32_t hdr = Pci::readConfig32(bdf.bus, bdf.device, bdf.function, ptr);
            if (static_cast<uint8_t>(hdr & 0xFFU) == capId) {
                outOffset = ptr;
                return true;
            }
            ptr = static_cast<uint8_t>((hdr >> 8U) & 0xFCU);
        }
        return false;
    }

    /// @brief Discover and programme a single-vector standard `PCI` `MSI` capability.
    /// @tparam PciIo 32-bit `PCI` configuration transport satisfying `PortIo32Device`.
    /// @param bdf Target `PCI` `BDF` coordinate.
    /// @param msg Validated Local `APIC` `MSI` message payload.
    /// @return True when `MSI` was programmed and `INTx` was disabled cleanly.
    /// @satisfies VICTORIOS-HAL-PCIE-001-05
    template <PortIo32Device PciIo> static bool programPciMsi(const PciBdf& bdf, const MsiMessage& msg) noexcept
    {
        if ((msg.address & 0xFFF00000ULL) != kLapicMsiBaseAddr)
            return false;
        uint8_t capOff = 0U;
        if (!findPciCapability<PciIo>(bdf, kPcieCapIdMsi, capOff))
            return false;
        using Pci                  = PciConfigSpace<PciIo>;
        const uint32_t capHdr      = Pci::readConfig32(bdf.bus, bdf.device, bdf.function, capOff);
        uint16_t ctrl              = static_cast<uint16_t>(capHdr >> 16U);
        const bool is64Bit         = (ctrl & (1U << 7U)) != 0U;
        const bool hasMask         = (ctrl & (1U << 8U)) != 0U;
        const uint32_t neededBytes = 12U + (is64Bit ? 4U : 0U) + (hasMask ? 4U : 0U);
        if ((capOff < 0x40U) || ((static_cast<uint32_t>(capOff) + neededBytes) > 0x100U))
            return false;
        ctrl = static_cast<uint16_t>(ctrl & ~0x0071U);
        Pci::writeConfig32(
            bdf.bus, bdf.device, bdf.function, capOff, (capHdr & 0x0000FFFFU) | (static_cast<uint32_t>(ctrl) << 16U));
        Pci::writeConfig32(bdf.bus, bdf.device, bdf.function, static_cast<uint8_t>(capOff + 0x04U),
            static_cast<uint32_t>(msg.address & 0xFFFFFFFFULL));
        if (is64Bit) {
            Pci::writeConfig32(bdf.bus, bdf.device, bdf.function, static_cast<uint8_t>(capOff + 0x08U),
                static_cast<uint32_t>(msg.address >> 32U));
            Pci::writeConfig32(bdf.bus, bdf.device, bdf.function, static_cast<uint8_t>(capOff + 0x0CU), msg.data);
            if (hasMask)
                Pci::writeConfig32(bdf.bus, bdf.device, bdf.function, static_cast<uint8_t>(capOff + 0x10U), 0U);
        } else {
            Pci::writeConfig32(bdf.bus, bdf.device, bdf.function, static_cast<uint8_t>(capOff + 0x08U), msg.data);
            if (hasMask)
                Pci::writeConfig32(bdf.bus, bdf.device, bdf.function, static_cast<uint8_t>(capOff + 0x0CU), 0U);
        }
        const uint32_t cmdSts = Pci::readConfig32(bdf.bus, bdf.device, bdf.function, kPcieRegCommandStatus);
        Pci::writeConfig32(
            bdf.bus, bdf.device, bdf.function, kPcieRegCommandStatus, (cmdSts & 0x0000FFFFU) | (1U << 10U));
        ctrl = static_cast<uint16_t>(ctrl | 0x0001U);
        Pci::writeConfig32(
            bdf.bus, bdf.device, bdf.function, capOff, (capHdr & 0x0000FFFFU) | (static_cast<uint32_t>(ctrl) << 16U));
        return true;
    }
};

} // namespace victorios::hal
