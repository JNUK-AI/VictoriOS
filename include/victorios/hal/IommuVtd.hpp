#pragma once

#include "victorios/hal/AcpiMadt.hpp"
#include "victorios/hal/LocalApic.hpp"
#include "victorios/mm/PageTable.hpp"

#include <stddef.h>
#include <stdint.h>

/// @brief Hardware Abstraction Layer (`HAL`) drivers and table parsers.
namespace victorios::hal {

/// @brief Maximum `DRHD` remapping units stored in `DmarInfo`.
inline constexpr size_t kMaxDmarUnits = 4U;

/// @brief `ACPI` `DMAR` structure type code for a `DRHD` hardware unit.
inline constexpr uint16_t kDmarTypeDrhd = 0U;

/// @brief `DRHD` flag bit indicating the unit covers all remaining `PCI` devices.
inline constexpr uint8_t kDmarDrhdIncludePciAll = static_cast<unsigned char>(1U << 0U);

/// @brief Minimum byte size of an `ACPI` `DMAR` `DRHD` entry.
inline constexpr uint16_t kDmarDrhdMinLen = 16U;

/// @brief `ACPI` `DMAR` maximum accepted table byte length.
inline constexpr uint32_t kDmarMaxLength = 65536U;

/// @brief Intel VT-d register offset for the version register (`VER_REG`).
inline constexpr uint32_t kVtdRegVer = 0x00U;

/// @brief Intel VT-d register offset for the capability register (`CAP_REG`).
inline constexpr uint32_t kVtdRegCap = 0x08U;

/// @brief Intel VT-d register offset for the extended capability register (`ECAP_REG`).
inline constexpr uint32_t kVtdRegEcap = 0x10U;

/// @brief Intel VT-d register offset for the global command register (`GCMD_REG`).
inline constexpr uint32_t kVtdRegGcmd = 0x18U;

/// @brief Intel VT-d register offset for the global status register (`GSTS_REG`).
inline constexpr uint32_t kVtdRegGsts = 0x1CU;

/// @brief Intel VT-d register offset for the root table address register (`RTADDR_REG`).
inline constexpr uint32_t kVtdRegRtaddr = 0x20U;

/// @brief Intel VT-d register offset for the context command register (`CCMD_REG`).
inline constexpr uint32_t kVtdRegCcmd = 0x28U;

/// @brief Intel VT-d register offset for the fault status register (`FSTS_REG`).
inline constexpr uint32_t kVtdRegFsts = 0x34U;

/// @brief Mask applied to `GSTS_REG` before writing `GCMD_REG` (Intel VT-d Sec. 10.4.4).
inline constexpr uint32_t kVtdGstsMask = 0x96FFFFFFU;

/// @brief `GCMD_REG`/`GSTS_REG` bit enabling `DMA` translation (`TE`).
inline constexpr uint32_t kVtdGcmdTe = 1U << 31U;

/// @brief `GCMD_REG`/`GSTS_REG` bit latching the root table pointer (`SRTP`).
inline constexpr uint32_t kVtdGcmdSrtp = 1U << 30U;

/// @brief `CCMD_REG` bit triggering context-cache invalidation (`ICC`).
inline constexpr uint64_t kVtdCcmdIcc = 1ULL << 63U;

/// @brief `CCMD_REG` request granularity selecting global invalidation (`CIRG = 01b`).
inline constexpr uint64_t kVtdCcmdCirgGlobal = 1ULL << 61U;

/// @brief `IOTLB_REG` bit triggering `IOTLB` invalidation (`IVT`).
inline constexpr uint64_t kVtdIotlbIvt = 1ULL << 63U;

/// @brief `IOTLB_REG` request granularity selecting global invalidation (`IIRG = 01b`).
inline constexpr uint64_t kVtdIotlbIirgGlobal = 1ULL << 60U;

/// @brief `IOTLB_REG` bit requesting read-buffer drain (`DR`).
inline constexpr uint64_t kVtdIotlbDr = 1ULL << 49U;

/// @brief `IOTLB_REG` bit requesting write-buffer drain (`DW`).
inline constexpr uint64_t kVtdIotlbDw = 1ULL << 48U;

/// @brief `CAP_REG` `SAGAW` bit indicating 39-bit 3-level `SLPT` support.
inline constexpr uint64_t kVtdCapSagaw39 = 1ULL << 9U;

/// @brief `CAP_REG` `SAGAW` bit indicating 48-bit 4-level `SLPT` support.
inline constexpr uint64_t kVtdCapSagaw48 = 1ULL << 10U;

/// @brief `FSTS_REG` bitmask covering primary fault overflow and pending fault bits.
inline constexpr uint32_t kVtdFstsPendingMask = 0x03U;

/// @brief `AGAW` context entry encoding for 39-bit 3-level `SLPT`.
inline constexpr uint8_t kVtdAw39Bit = 1U;

/// @brief `AGAW` context entry encoding for 48-bit 4-level `SLPT`.
inline constexpr uint8_t kVtdAw48Bit = 2U;

/// @brief Second-level page-table entry bit granting `DMA` read access.
inline constexpr uint64_t kVtdSlRead = 1ULL << 0U;

/// @brief Second-level page-table entry bit granting `DMA` write access.
inline constexpr uint64_t kVtdSlWrite = 1ULL << 1U;

/// @brief Root and context entry present bit.
inline constexpr uint64_t kVtdEntryPresent = 1ULL << 0U;

/// @brief Mask extracting a 4 kB-aligned physical address from VT-d entries.
inline constexpr uint64_t kVtdAddrMask = 0x000FFFFFFFFFF000ULL;

/// @brief Number of entries in one 4 kB VT-d root, context, or `SLPT` page.
inline constexpr size_t kVtdRootEntries = 256U;

/// @brief Number of 64-bit entries in one 4 kB `SLPT` table page.
inline constexpr size_t kVtdSlptEntries = 512U;

/// @brief Maximum polling iterations for VT-d hardware command completion.
inline constexpr uint32_t kVtdPollLimit = 100000U;

/// @brief Maximum supported `PCI` device slot index.
inline constexpr uint8_t kVtdMaxPciDevices = 32U;

/// @brief Maximum supported `PCI` function index.
inline constexpr uint8_t kVtdMaxPciFunctions = 8U;

/// @brief Packed `ACPI` `DMAR` header preceding remapping structure records.
/// @satisfies VICTORIOS-SEC-IOMMU-001
struct [[gnu::packed]] AcpiDmarHeader {
    /// @brief Standard 36-byte `ACPI` `SDT` header (`"DMAR"`).
    AcpiSdtHeader sdt;
    /// @brief Host address width minus one in bits.
    uint8_t hostAddressWidth;
    /// @brief `DMAR` capability flags byte.
    uint8_t flags;
    /// @brief Reserved zero bytes required by the `ACPI` `DMAR` specification.
    uint8_t reserved[10];
};

static_assert(sizeof(AcpiDmarHeader) == 48U, "AcpiDmarHeader must be 48 bytes");

/// @brief Discovered `DRHD` hardware remapping unit from `ACPI` `DMAR`.
/// @satisfies VICTORIOS-SEC-IOMMU-001
struct DrhdUnit {
    /// @brief Page-aligned physical `MMIO` base address of the VT-d unit.
    uint64_t registerBase { 0ULL };
    /// @brief `PCI` segment group number covered by this unit.
    uint16_t segment { 0U };
    /// @brief True when the unit sets the `INCLUDE_PCI_ALL` flag.
    bool includePciAll { false };
    /// @brief Host address width minus one copied from the `DMAR` header.
    uint8_t hostAddressWidth { 0U };
};

/// @brief Aggregated `DRHD` topology parsed from the `ACPI` `DMAR` table.
/// @satisfies VICTORIOS-SEC-IOMMU-001
struct DmarInfo {
    /// @brief Parsed `DRHD` unit descriptors.
    DrhdUnit units[kMaxDmarUnits] {};
    /// @brief Count of valid descriptors stored in `units`.
    size_t unitCount { 0U };
    /// @brief Host address width minus one reported by the `DMAR` header.
    uint8_t hostAddressWidth { 0U };
};

/// @brief 16-byte Intel VT-d root table entry mapping one `PCI` bus to a context table.
/// @satisfies VICTORIOS-SEC-IOMMU-001
struct VtdRootEntry {
    /// @brief Low 64-bit word holding present bit and context-table physical address.
    uint64_t lo { 0ULL };
    /// @brief High 64-bit reserved word.
    uint64_t hi { 0ULL };
};

static_assert(sizeof(VtdRootEntry) == 16U, "VtdRootEntry must be 16 bytes");

/// @brief 16-byte Intel VT-d context table entry binding one `PCI` function to a domain.
/// @satisfies VICTORIOS-SEC-IOMMU-001
struct VtdContextEntry {
    /// @brief Low 64-bit word holding present bit and `SLPT` root physical address.
    uint64_t lo { 0ULL };
    /// @brief High 64-bit word holding `AGAW` encoding and domain identifier.
    uint64_t hi { 0ULL };
};

static_assert(sizeof(VtdContextEntry) == 16U, "VtdContextEntry must be 16 bytes");

/// @brief Concept-parameterized `ACPI` `DMAR` parser locating Intel VT-d units.
/// @tparam Mem Physical memory reader satisfying `PhysReadBackend`.
/// @satisfies VICTORIOS-SEC-IOMMU-001
template <PhysReadBackend Mem> class AcpiDmarParser {
public:
    /// @brief Locate and parse the `ACPI` `DMAR` table starting from `rsdpPhys`.
    /// @satisfies `VICTORIOS-SEC-IOMMU-001`
    /// @param rsdpPhys Physical address of the `ACPI` `RSDP` structure.
    /// @param outInfo Output `DmarInfo` populated on success.
    /// @return True when valid `RSDP`, `RSDT`/`XSDT`, and `DMAR` tables parse cleanly.
    static bool parse(uint64_t rsdpPhys, DmarInfo& outInfo) noexcept
    {
        outInfo                    = DmarInfo {};
        const AcpiDmarHeader* dmar = locateDmar(rsdpPhys);
        if (dmar == nullptr)
            return false;

        outInfo.hostAddressWidth = dmar->hostAddressWidth;
        const auto* bytes        = static_cast<const uint8_t*>(static_cast<const void*>(dmar));
        size_t offset            = sizeof(AcpiDmarHeader);
        const size_t totalLen    = static_cast<size_t>(dmar->sdt.length);

        while (offset + 4U <= totalLen) {
            const uint16_t recType = readUnaligned16(bytes + offset);
            const uint16_t recLen  = readUnaligned16(bytes + offset + 2U);
            if ((recLen < 4U) || (offset + recLen > totalLen))
                return false;
            if ((recType == kDmarTypeDrhd) && !parseDrhdRecord(bytes + offset, recLen, dmar->hostAddressWidth, outInfo))
                return false;
            offset += recLen;
        }
        return true;
    }

private:
    /// @brief Check whether an `RSDP` provides a valid `ACPI` 2.0+ `XSDT` pointer.
    /// @param rsdp Validated `ACPI` `RSDP` structure.
    /// @return True when `XSDT` revision, length, address, and extended checksum are valid.
    static bool hasValidXsdt(const AcpiRsdp& rsdp) noexcept
    {
        return (rsdp.revision >= 2U) && (rsdp.xsdtAddress != 0ULL) && (rsdp.length >= sizeof(AcpiRsdp))
            && (sumBytes(&rsdp, sizeof(AcpiRsdp)) == 0U);
    }

    /// @brief Validate `RSDP` and resolve the mapped `ACPI` `DMAR` header pointer.
    /// @param rsdpPhys Physical address of AcpiRsdp.
    /// @return Pointer to validated AcpiDmarHeader, or nullptr on failure.
    static const AcpiDmarHeader* locateDmar(uint64_t rsdpPhys) noexcept
    {
        if (rsdpPhys == 0ULL)
            return nullptr;

        const auto* rsdp = static_cast<const AcpiRsdp*>(Mem::readPtr(rsdpPhys));
        if ((rsdp == nullptr) || !matchesSig(rsdp->signature, "RSD PTR ", kAcpiRsdpSigLen))
            return nullptr;
        if (sumBytes(rsdp, kAcpiRsdpV1Len) != 0U)
            return nullptr;

        uint64_t dmarPhys = hasValidXsdt(*rsdp) ? findDmarInSdt(rsdp->xsdtAddress, true) : 0ULL;
        if ((dmarPhys == 0ULL) && (rsdp->rsdtAddress != 0U))
            dmarPhys = findDmarInSdt(static_cast<uint64_t>(rsdp->rsdtAddress), false);
        if (dmarPhys == 0ULL)
            return nullptr;

        const auto* dmar = static_cast<const AcpiDmarHeader*>(Mem::readPtr(dmarPhys));
        if ((dmar == nullptr) || !validateSdtHeader(&dmar->sdt, "DMAR", sizeof(AcpiDmarHeader)))
            return nullptr;
        return dmar;
    }

    /// @brief Validate one `ACPI` `SDT` header signature, length bounds, and checksum.
    /// @param sdt Pointer to the `ACPI` `SDT` header.
    /// @param expectedSig Four-byte expected ASCII signature.
    /// @param minLength Minimum required table byte length.
    /// @return True when signature, bounds, and checksum are valid.
    static bool validateSdtHeader(const AcpiSdtHeader* sdt, const char* expectedSig, size_t minLength) noexcept
    {
        if ((sdt == nullptr) || !matchesSig(sdt->signature, expectedSig, 4U))
            return false;
        if ((sdt->length < minLength) || (sdt->length > kDmarMaxLength))
            return false;
        return sumBytes(sdt, sdt->length) == 0U;
    }

    /// @brief Decode one DRHD record and append valid units into DmarInfo.
    /// @param record Pointer to the start of the DRHD record.
    /// @param recLen Byte length of the DRHD record.
    /// @param haw Host address width minus one from the DMAR header.
    /// @param outInfo Aggregated DMAR topology updated in place.
    /// @return True when the record length is valid.
    static bool parseDrhdRecord(const uint8_t* record, uint16_t recLen, uint8_t haw, DmarInfo& outInfo) noexcept
    {
        if (recLen < kDmarDrhdMinLen)
            return false;
        const uint8_t flags    = record[4U];
        const uint16_t segment = readUnaligned16(record + 6U);
        const uint64_t regBase = readUnaligned64(record + 8U);
        if ((regBase != 0ULL) && ((regBase & (victorios::mm::kPageSize4K - 1ULL)) == 0ULL)
            && (outInfo.unitCount < kMaxDmarUnits)) {
            DrhdUnit& unit    = outInfo.units[outInfo.unitCount++];
            unit.registerBase = regBase;
            unit.segment      = segment;
            unit.includePciAll
                = (static_cast<unsigned int>(flags) & static_cast<unsigned int>(kDmarDrhdIncludePciAll)) != 0U;
            unit.hostAddressWidth = haw;
        }
        return true;
    }
    /// @brief Compare `len` ASCII bytes against an expected table signature string.
    /// @param actual Pointer to table signature bytes.
    /// @param expected Expected signature string literal.
    /// @param len Byte length to compare.
    /// @return True when all bytes match identically.
    static bool matchesSig(const char* actual, const char* expected, size_t len) noexcept
    {
        for (size_t i = 0U; i < len; ++i) {
            if (actual[i] != expected[i])
                return false;
        }
        return true;
    }

    /// @brief Compute the modulo-256 byte sum over an `ACPI` table buffer.
    /// @param data Pointer to table bytes.
    /// @param len Byte length to sum.
    /// @return Eight-bit sum modulo 256 (`0` indicates a valid checksum).
    static uint8_t sumBytes(const void* data, size_t len) noexcept
    {
        const auto* bytes = static_cast<const uint8_t*>(data);
        uint8_t sum       = 0U;
        for (size_t i = 0U; i < len; ++i)
            sum = static_cast<uint8_t>(sum + bytes[i]);
        return sum;
    }

    /// @brief Read a little-endian 16-bit unsigned value from a byte pointer.
    /// @param ptr Pointer to at least two readable bytes.
    /// @return Decoded 16-bit unsigned value.
    static uint16_t readUnaligned16(const uint8_t* ptr) noexcept
    {
        return static_cast<unsigned short>(static_cast<unsigned int>(static_cast<uint16_t>(ptr[0]))
            | static_cast<uint16_t>(static_cast<unsigned int>(ptr[1]) << 8U));
    }

    /// @brief Read a little-endian 32-bit unsigned value from a byte pointer.
    /// @param ptr Pointer to at least four readable bytes.
    /// @return Decoded 32-bit unsigned value.
    static uint32_t readUnaligned32(const uint8_t* ptr) noexcept
    {
        return static_cast<uint32_t>(ptr[0]) | (static_cast<uint32_t>(ptr[1]) << 8U)
            | (static_cast<uint32_t>(ptr[2]) << 16U) | (static_cast<uint32_t>(ptr[3]) << 24U);
    }

    /// @brief Read a little-endian 64-bit unsigned value from a byte pointer.
    /// @param ptr Pointer to at least eight readable bytes.
    /// @return Decoded 64-bit unsigned value.
    static uint64_t readUnaligned64(const uint8_t* ptr) noexcept
    {
        return static_cast<uint64_t>(readUnaligned32(ptr)) | (static_cast<uint64_t>(readUnaligned32(ptr + 4U)) << 32U);
    }

    /// @brief Search a validated `RSDT` or `XSDT` for the `"DMAR"` table address.
    /// @param sdtPhys Physical base address of the root `RSDT` or `XSDT`.
    /// @param isXsdt True for 64-bit `XSDT` entries, or false for 32-bit `RSDT` entries.
    /// @return Physical address of the `"DMAR"` table, or zero when absent.
    static uint64_t findDmarInSdt(uint64_t sdtPhys, bool isXsdt) noexcept
    {
        const auto* sdt = static_cast<const AcpiSdtHeader*>(Mem::readPtr(sdtPhys));
        if (!validateSdtHeader(sdt, isXsdt ? "XSDT" : "RSDT", sizeof(AcpiSdtHeader)))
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
            const auto* child = static_cast<const AcpiSdtHeader*>(Mem::readPtr(childPhys));
            if ((child != nullptr) && matchesSig(child->signature, "DMAR", 4U))
                return childPhys;
        }
        return 0ULL;
    }
};

/// @brief Builder for Intel VT-d root, context, and second-level translation tables.
/// @tparam Backend Frame allocator satisfying `victorios::mm::PageFrameBackend`.
/// @satisfies VICTORIOS-SEC-IOMMU-001
template <victorios::mm::PageFrameBackend Backend> class VtdDomainTable {
public:
    /// @brief Construct a domain table builder bound to `backend`.
    /// @param backend Frame allocator used for VT-d table pages.
    explicit constexpr VtdDomainTable(Backend& backend) noexcept
        : m_backend(backend)
    {
    }

    /// @brief Allocate the root table and select the `AGAW` translation depth.
    /// @satisfies `VICTORIOS-SEC-IOMMU-001`
    /// @param awCode `kVtdAw39Bit` for 3-level or `kVtdAw48Bit` for 4-level tables.
    /// @return True when initialisation succeeds.
    bool initialize(uint8_t awCode) noexcept
    {
        if ((awCode != kVtdAw39Bit) && (awCode != kVtdAw48Bit))
            return false;
        const uint64_t root = m_backend.allocateZeroedFrame();
        if (root == 0ULL)
            return false;
        m_rootTablePhys = root;
        m_awCode        = awCode;
        return true;
    }

    /// @brief Allocate an empty `SLPT` root page for a new translation domain.
    /// @satisfies `VICTORIOS-SEC-IOMMU-001`
    /// @param domainId Non-zero hardware domain identifier.
    /// @param outSlptRoot Output physical address of the allocated `SLPT` root.
    /// @return True when allocation succeeds.
    bool createDomain(uint16_t domainId, uint64_t& outSlptRoot) const noexcept
    {
        outSlptRoot = 0ULL;
        if ((m_rootTablePhys == 0ULL) || (domainId == 0U))
            return false;
        const uint64_t root = m_backend.allocateZeroedFrame();
        if (root == 0ULL)
            return false;
        outSlptRoot = root;
        return true;
    }

    /// @brief Map contiguous `IOVA` pages to physical `DMA` frames in one domain.
    /// @satisfies `VICTORIOS-SEC-IOMMU-001`
    /// @param slptRoot Physical base address of the domain `SLPT` root table.
    /// @param iovaBase Page-aligned starting `IOVA` address.
    /// @param physBase Page-aligned starting physical frame address.
    /// @param pageCount Positive count of 4 kB pages to map.
    /// @param writable True to allow device `DMA` writes, or false for read-only.
    /// @return True when every page maps without overflow or exhaustion.
    bool mapDmaRange(
        uint64_t slptRoot, uint64_t iovaBase, uint64_t physBase, size_t pageCount, bool writable) const noexcept
    {
        if (!isValidDmaRange(slptRoot, iovaBase, physBase, pageCount))
            return false;

        const uint64_t leafFlags = kVtdSlRead | (writable ? kVtdSlWrite : 0ULL);
        for (size_t i = 0U; i < pageCount; ++i) {
            const uint64_t offset = static_cast<uint64_t>(i) * victorios::mm::kPageSize4K;
            if (!mapSinglePage(slptRoot, iovaBase + offset, physBase + offset, leafFlags))
                return false;
        }
        return true;
    }

    /// @brief Translate an `IOVA` through `slptRoot` into a physical frame and flags.
    /// @satisfies `VICTORIOS-SEC-IOMMU-001`
    /// @param slptRoot Physical base address of the domain `SLPT` root table.
    /// @param iova Target `IOVA` address.
    /// @param outPhys Output mapped 4 kB physical frame base address.
    /// @param outFlags Output second-level permission bits.
    /// @return True when every translation level grants access and resolves a leaf.
    bool translateDma(uint64_t slptRoot, uint64_t iova, uint64_t& outPhys, uint64_t& outFlags) const noexcept
    {
        outPhys  = 0ULL;
        outFlags = 0ULL;
        if ((m_rootTablePhys == 0ULL) || (slptRoot == 0ULL) || ((slptRoot & ~kVtdAddrMask) != 0ULL))
            return false;
        if (iova >= maxIovaForAw())
            return false;

        uint64_t tablePhys  = slptRoot;
        const size_t levels = levelCount();
        for (size_t lvl = levels; lvl > 0U; --lvl) {
            const auto* table = static_cast<const uint64_t*>(m_backend.physToVirt(tablePhys));
            if (table == nullptr)
                return false;
            const uint32_t shift = static_cast<uint32_t>(12U + ((lvl - 1U) * 9U));
            const size_t idx     = static_cast<size_t>((iova >> shift) & 0x1FFULL);
            const uint64_t entry = table[idx];
            if ((entry & kVtdSlRead) == 0ULL)
                return false;
            if (lvl == 1U) {
                outPhys  = entry & kVtdAddrMask;
                outFlags = entry & (kVtdSlRead | kVtdSlWrite);
                return true;
            }
            tablePhys = entry & kVtdAddrMask;
            if (tablePhys == 0ULL)
                return false;
        }
        return false;
    }

    /// @brief Bind a `PCI` bus, device, and function to a translation domain.
    /// @satisfies `VICTORIOS-SEC-IOMMU-001`
    /// @param bus `PCI` bus number.
    /// @param device `PCI` device slot (`0..31`).
    /// @param function `PCI` function number (`0..7`).
    /// @param domainId Non-zero hardware domain identifier.
    /// @param slptRoot Page-aligned physical base of the domain `SLPT` root table.
    /// @return True when the context entry binds cleanly.
    bool attachDevice(
        uint8_t bus, uint8_t device, uint8_t function, uint16_t domainId, uint64_t slptRoot) const noexcept
    {
        if ((m_rootTablePhys == 0ULL) || (device >= kVtdMaxPciDevices) || (function >= kVtdMaxPciFunctions)
            || (domainId == 0U) || (slptRoot == 0ULL))
            return false;
        if ((slptRoot & ~kVtdAddrMask) != 0ULL)
            return false;

        auto* rootTable = static_cast<VtdRootEntry*>(m_backend.physToVirt(m_rootTablePhys));
        if (rootTable == nullptr)
            return false;

        VtdRootEntry& rootEntry = rootTable[bus];
        uint64_t ctxTablePhys   = 0ULL;
        if ((rootEntry.lo & kVtdEntryPresent) == 0ULL) {
            ctxTablePhys = m_backend.allocateZeroedFrame();
            if (ctxTablePhys == 0ULL)
                return false;
            rootEntry.hi = 0ULL;
            rootEntry.lo = (ctxTablePhys & kVtdAddrMask) | kVtdEntryPresent;
        } else {
            ctxTablePhys = rootEntry.lo & kVtdAddrMask;
        }

        auto* ctxTable = static_cast<VtdContextEntry*>(m_backend.physToVirt(ctxTablePhys));
        if (ctxTable == nullptr)
            return false;

        const size_t devfn = (static_cast<size_t>(device) << 3U) | static_cast<size_t>(function);
        ctxTable[devfn].hi = (static_cast<uint64_t>(domainId) << 8U) | static_cast<uint64_t>(m_awCode);
        ctxTable[devfn].lo = (slptRoot & kVtdAddrMask) | kVtdEntryPresent;
        return true;
    }

    /// @brief Query whether a `PCI` function is attached to a translation domain.
    /// @param bus `PCI` bus number.
    /// @param device `PCI` device slot (`0..31`).
    /// @param function `PCI` function number (`0..7`).
    /// @param outDomainId Output bound domain identifier.
    /// @param outSlptRoot Output physical address of the bound `SLPT` root.
    /// @return True when both root and context entries are present.
    bool isDeviceAttached(
        uint8_t bus, uint8_t device, uint8_t function, uint16_t& outDomainId, uint64_t& outSlptRoot) const noexcept
    {
        outDomainId = 0U;
        outSlptRoot = 0ULL;
        if ((m_rootTablePhys == 0ULL) || (device >= kVtdMaxPciDevices) || (function >= kVtdMaxPciFunctions))
            return false;

        const auto* rootTable = static_cast<const VtdRootEntry*>(m_backend.physToVirt(m_rootTablePhys));
        if ((rootTable == nullptr) || ((rootTable[bus].lo & kVtdEntryPresent) == 0ULL))
            return false;

        const uint64_t ctxTablePhys = rootTable[bus].lo & kVtdAddrMask;
        const auto* ctxTable        = static_cast<const VtdContextEntry*>(m_backend.physToVirt(ctxTablePhys));
        if (ctxTable == nullptr)
            return false;

        const size_t devfn = (static_cast<size_t>(device) << 3U) | static_cast<size_t>(function);
        if ((ctxTable[devfn].lo & kVtdEntryPresent) == 0ULL)
            return false;

        outDomainId = static_cast<uint16_t>((ctxTable[devfn].hi >> 8U) & 0xFFFFU);
        outSlptRoot = ctxTable[devfn].lo & kVtdAddrMask;
        return true;
    }

    /// @brief Return the physical base address of the VT-d root table.
    /// @return Root table physical address, or zero before initialisation.
    uint64_t rootTablePhys() const noexcept
    {
        return m_rootTablePhys;
    }

    /// @brief Return the configured `AGAW` context-entry width code.
    /// @return `kVtdAw39Bit`, `kVtdAw48Bit`, or zero before initialisation.
    uint8_t addressWidthCode() const noexcept
    {
        return m_awCode;
    }

private:
    /// @brief Validate alignment, non-zero bounds, and overflow safety for a DMA range.
    /// @param slptRoot Physical base address of the domain SLPT root table.
    /// @param iovaBase Page-aligned starting IOVA address.
    /// @param physBase Page-aligned starting physical frame address.
    /// @param pageCount Positive count of 4 kB pages to map.
    /// @return True when all addresses are aligned and within hardware bounds.
    bool isValidDmaRange(uint64_t slptRoot, uint64_t iovaBase, uint64_t physBase, size_t pageCount) const noexcept
    {
        if ((m_rootTablePhys == 0ULL) || (slptRoot == 0ULL) || (iovaBase == 0ULL) || (physBase == 0ULL)
            || (pageCount == 0U))
            return false;
        constexpr uint64_t kPageMask = victorios::mm::kPageSize4K - 1ULL;
        if (((slptRoot & ~kVtdAddrMask) != 0ULL) || ((iovaBase & kPageMask) != 0ULL)
            || ((physBase & kPageMask) != 0ULL))
            return false;
        if (pageCount > (UINT64_MAX / victorios::mm::kPageSize4K))
            return false;
        const uint64_t spanBytes = static_cast<uint64_t>(pageCount) * victorios::mm::kPageSize4K;
        const uint64_t maxIova   = maxIovaForAw();
        return (iovaBase < maxIova) && (spanBytes <= (maxIova - iovaBase)) && (physBase <= (UINT64_MAX - spanBytes));
    }

    /// @brief Return the page-table depth for the active `AGAW` encoding.
    /// @return `3` for 39-bit or `4` for 48-bit address spaces.
    size_t levelCount() const noexcept
    {
        return m_awCode == kVtdAw48Bit ? 4U : 3U;
    }

    /// @brief Return the exclusive upper `IOVA` bound for the active `AGAW`.
    /// @return Exclusive byte limit (`1 << 39` or `1 << 48`).
    uint64_t maxIovaForAw() const noexcept
    {
        return m_awCode == kVtdAw48Bit ? (1ULL << 48U) : (1ULL << 39U);
    }

    /// @brief Map one 4 kB `IOVA` page to `physAddr` inside `slptRoot`.
    /// @param slptRoot Physical base address of the domain `SLPT` root table.
    /// @param iova Page-aligned `IOVA` address.
    /// @param physAddr Page-aligned target physical frame address.
    /// @param leafFlags Permission bits written to the leaf entry.
    /// @return True when all intermediate tables allocate and the leaf updates.
    bool mapSinglePage(uint64_t slptRoot, uint64_t iova, uint64_t physAddr, uint64_t leafFlags) const noexcept
    {
        uint64_t tablePhys  = slptRoot;
        const size_t levels = levelCount();
        for (size_t lvl = levels; lvl > 0U; --lvl) {
            auto* table = static_cast<uint64_t*>(m_backend.physToVirt(tablePhys));
            if (table == nullptr)
                return false;
            const uint32_t shift = static_cast<uint32_t>(12U + ((lvl - 1U) * 9U));
            const size_t idx     = static_cast<size_t>((iova >> shift) & 0x1FFULL);
            if (lvl == 1U) {
                table[idx] = (physAddr & kVtdAddrMask) | leafFlags;
                return true;
            }
            if ((table[idx] & kVtdSlRead) == 0ULL) {
                const uint64_t nextPhys = m_backend.allocateZeroedFrame();
                if (nextPhys == 0ULL)
                    return false;
                table[idx] = (nextPhys & kVtdAddrMask) | kVtdSlRead | kVtdSlWrite;
            }
            tablePhys = table[idx] & kVtdAddrMask;
        }
        return false;
    }

    /// @brief Physical frame allocator backend.
    Backend& m_backend;
    /// @brief Physical base address of the 4 kB VT-d root table.
    uint64_t m_rootTablePhys { 0ULL };
    /// @brief Selected `AGAW` encoding (`kVtdAw39Bit` or `kVtdAw48Bit`).
    uint8_t m_awCode { 0U };
};

/// @brief Concept-parameterized Intel VT-d hardware register controller.
/// @tparam Mmio Register access backend satisfying `Mmio64Device`.
/// @satisfies VICTORIOS-SEC-IOMMU-001
template <Mmio64Device Mmio> class IommuVtd {
public:
    /// @brief Probe VT-d capability registers and compute the `IOTLB` register offset.
    /// @satisfies `VICTORIOS-SEC-IOMMU-001`
    /// @param mmioBase Mapped virtual base address of the VT-d register page.
    /// @return True when supported `SAGAW` width and valid `IOTLB` offset exist.
    bool probe(uintptr_t mmioBase) noexcept
    {
        m_mmioBase    = 0U;
        m_awCode      = 0U;
        m_iotlbOffset = 0U;
        if (mmioBase == 0U)
            return false;

        const uint64_t cap  = Mmio::read64(mmioBase, kVtdRegCap);
        const uint64_t ecap = Mmio::read64(mmioBase, kVtdRegEcap);

        uint8_t awCode = 0U;
        if ((cap & kVtdCapSagaw48) != 0ULL)
            awCode = kVtdAw48Bit;
        else if ((cap & kVtdCapSagaw39) != 0ULL)
            awCode = kVtdAw39Bit;
        else
            return false;

        const uint32_t iotlbOffset = static_cast<uint32_t>(((ecap >> 8U) & 0x3FFULL) * 16ULL);
        if ((iotlbOffset == 0U) || (iotlbOffset + 0x10U > victorios::mm::kPageSize4K))
            return false;

        m_mmioBase    = mmioBase;
        m_awCode      = awCode;
        m_iotlbOffset = iotlbOffset;
        return true;
    }

    /// @brief Program `RTADDR_REG` and latch it via `GCMD_REG.SRTP`.
    /// @satisfies `VICTORIOS-SEC-IOMMU-001`
    /// @param rootTablePhys Non-zero 4 kB-aligned physical address of the root table.
    /// @return True when hardware acknowledges `SRTP` inside `kVtdPollLimit`.
    bool setRootTable(uint64_t rootTablePhys) const noexcept
    {
        if ((m_mmioBase == 0U) || (rootTablePhys == 0ULL) || ((rootTablePhys & ~kVtdAddrMask) != 0ULL))
            return false;

        Mmio::write64(m_mmioBase, kVtdRegRtaddr, rootTablePhys & kVtdAddrMask);
        const uint32_t status = Mmio::read32(m_mmioBase, kVtdRegGsts) & kVtdGstsMask;
        Mmio::write32(m_mmioBase, kVtdRegGcmd, status | kVtdGcmdSrtp);
        return pollStatusSet(kVtdRegGsts, kVtdGcmdSrtp);
    }

    /// @brief Issue global context-cache and `IOTLB` invalidations.
    /// @satisfies `VICTORIOS-SEC-IOMMU-001`
    /// @return True when both invalidation commands complete inside `kVtdPollLimit`.
    bool invalidateGlobal() const noexcept
    {
        if ((m_mmioBase == 0U) || (m_iotlbOffset == 0U))
            return false;

        Mmio::write64(m_mmioBase, kVtdRegCcmd, kVtdCcmdIcc | kVtdCcmdCirgGlobal);
        if (!pollMaskClear64(kVtdRegCcmd, kVtdCcmdIcc))
            return false;

        const uint32_t iotlbReg = m_iotlbOffset + 0x08U;
        Mmio::write64(m_mmioBase, iotlbReg, kVtdIotlbIvt | kVtdIotlbIirgGlobal | kVtdIotlbDr | kVtdIotlbDw);
        return pollMaskClear64(iotlbReg, kVtdIotlbIvt);
    }

    /// @brief Enable VT-d `DMA` translation by asserting `GCMD_REG.TE`.
    /// @satisfies `VICTORIOS-SEC-IOMMU-001`
    /// @return True when hardware acknowledges `TE` inside `kVtdPollLimit`.
    bool enableTranslation() const noexcept
    {
        if (m_mmioBase == 0U)
            return false;

        const uint32_t status = Mmio::read32(m_mmioBase, kVtdRegGsts) & kVtdGstsMask;
        Mmio::write32(m_mmioBase, kVtdRegGcmd, status | kVtdGcmdTe);
        return pollStatusSet(kVtdRegGsts, kVtdGcmdTe);
    }

    /// @brief Check whether the VT-d unit reports a pending or overflowed fault.
    /// @return True when `FSTS_REG` has `PFO` or `PPF` set.
    bool hasPendingFault() const noexcept
    {
        if (m_mmioBase == 0U)
            return false;
        return (Mmio::read32(m_mmioBase, kVtdRegFsts) & kVtdFstsPendingMask) != 0U;
    }

    /// @brief Return the selected `AGAW` code discovered by `probe()`.
    /// @return `kVtdAw39Bit`, `kVtdAw48Bit`, or zero when unprobed.
    uint8_t addressWidthCode() const noexcept
    {
        return m_awCode;
    }

    /// @brief Return the `IOTLB` register block byte offset discovered by `probe()`.
    /// @return Byte offset inside the VT-d `MMIO` page, or zero when unprobed.
    uint32_t iotlbOffset() const noexcept
    {
        return m_iotlbOffset;
    }

private:
    /// @brief Poll a 32-bit register until every bit in `mask` reads set.
    /// @param offset Register byte offset.
    /// @param mask Bitmask that must read set.
    /// @return True when `mask` sets within `kVtdPollLimit` reads.
    bool pollStatusSet(uint32_t offset, uint32_t mask) const noexcept
    {
        for (uint32_t i = 0U; i < kVtdPollLimit; ++i) {
            if ((Mmio::read32(m_mmioBase, offset) & mask) == mask)
                return true;
        }
        return false;
    }

    /// @brief Poll a 64-bit register until every bit in `mask` reads clear.
    /// @param offset Register byte offset.
    /// @param mask Bitmask that must read clear.
    /// @return True when `mask` clears within `kVtdPollLimit` reads.
    bool pollMaskClear64(uint32_t offset, uint64_t mask) const noexcept
    {
        for (uint32_t i = 0U; i < kVtdPollLimit; ++i) {
            if ((Mmio::read64(m_mmioBase, offset) & mask) == 0ULL)
                return true;
        }
        return false;
    }

    /// @brief Mapped virtual base address of the VT-d `MMIO` register page.
    uintptr_t m_mmioBase { 0U };
    /// @brief Selected `AGAW` code (`kVtdAw39Bit` or `kVtdAw48Bit`).
    uint8_t m_awCode { 0U };
    /// @brief Byte offset of the `IOTLB` register block inside the `MMIO` page.
    uint32_t m_iotlbOffset { 0U };
};

} // namespace victorios::hal
