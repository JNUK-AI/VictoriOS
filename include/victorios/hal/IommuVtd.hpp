#pragma once

#include "victorios/hal/AcpiMadt.hpp"
#include "victorios/hal/IommuVtdHw.hpp"
#include "victorios/mm/PageTable.hpp"

#include <stddef.h>
#include <stdint.h>

/// @brief Hardware Abstraction Layer (`HAL`) drivers and table parsers.
namespace victorios::hal {

/// @brief Packed `ACPI` `DMAR` header preceding remapping structure records.
/// @satisfies VICTORIOS-SEC-IOMMU-001-01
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

/// @brief Concept-parameterized `ACPI` `DMAR` parser locating Intel VT-d units.
/// @tparam Mem Physical memory reader satisfying `PhysReadBackend`.
/// @satisfies VICTORIOS-SEC-IOMMU-001-01
template <PhysReadBackend Mem> class AcpiDmarParser {
public:
    /// @brief Locate and parse the `ACPI` `DMAR` table starting from `rsdpPhys`.
    /// @param rsdpPhys Physical address of the `ACPI` `RSDP` structure.
    /// @param outInfo Output `DmarInfo` populated on success.
    /// @return True when valid `RSDP`, `RSDT`/`XSDT`, and `DMAR` tables parse cleanly.
    /// @satisfies VICTORIOS-SEC-IOMMU-001-01
    static bool parse(uint64_t rsdpPhys, DmarInfo& outInfo) noexcept
    {
        outInfo                    = DmarInfo {};
        const AcpiDmarHeader* dmar = locateDmar(rsdpPhys);
        if (dmar == nullptr) {
            return false;
        }
        outInfo.hostAddressWidth = dmar->hostAddressWidth;
        const auto* bytes        = static_cast<const uint8_t*>(static_cast<const void*>(dmar));
        size_t offset            = sizeof(AcpiDmarHeader);
        const size_t totalLen    = static_cast<size_t>(dmar->sdt.length);

        while (offset + 4U <= totalLen) {
            const uint16_t recType = readUnaligned16(bytes + offset);
            const uint16_t recLen  = readUnaligned16(bytes + offset + 2U);
            if ((recLen < 4U) || (offset + recLen > totalLen)) {
                return false;
            }
            if ((recType == kDmarTypeDrhd)
                && !parseDrhdRecord(bytes + offset, recLen, dmar->hostAddressWidth, outInfo)) {
                return false;
            }
            if ((recType == kDmarTypeRmrr) && !parseRmrrRecord(bytes + offset, recLen, outInfo)) {
                return false;
            }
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
    /// @param rsdpPhys Physical address of `AcpiRsdp`.
    /// @return Pointer to validated `AcpiDmarHeader`, or nullptr on failure.
    static const AcpiDmarHeader* locateDmar(uint64_t rsdpPhys) noexcept
    {
        if (rsdpPhys == 0ULL) {
            return nullptr;
        }
        const auto* rsdp = static_cast<const AcpiRsdp*>(readChecked(rsdpPhys, kAcpiRsdpV1Len));
        if ((rsdp == nullptr) || !matchesSig(rsdp->signature, "RSD PTR ", kAcpiRsdpSigLen)) {
            return nullptr;
        }
        if (sumBytes(rsdp, kAcpiRsdpV1Len) != 0U) {
            return nullptr;
        }
        const bool useV2  = (readChecked(rsdpPhys, sizeof(AcpiRsdp)) != nullptr) && hasValidXsdt(*rsdp);
        uint64_t dmarPhys = useV2 ? findDmarInSdt(rsdp->xsdtAddress, true) : 0ULL;
        if ((dmarPhys == 0ULL) && (rsdp->rsdtAddress != 0U)) {
            dmarPhys = findDmarInSdt(static_cast<uint64_t>(rsdp->rsdtAddress), false);
        }
        if (dmarPhys == 0ULL) {
            return nullptr;
        }
        const auto* dmar = static_cast<const AcpiDmarHeader*>(readChecked(dmarPhys, sizeof(AcpiDmarHeader)));
        if ((dmar == nullptr) || !validateSdtHeader(&dmar->sdt, "DMAR", sizeof(AcpiDmarHeader))) {
            return nullptr;
        }
        return (readChecked(dmarPhys, dmar->sdt.length) != nullptr) ? dmar : nullptr;
    }

    /// @brief Validate one `ACPI` `SDT` header signature, length bounds, and checksum.
    /// @param sdt Pointer to the `ACPI` `SDT` header.
    /// @param expectedSig Four-byte expected ASCII signature.
    /// @param minLength Minimum required table byte length.
    /// @return True when signature, bounds, and checksum are valid.
    static bool validateSdtHeader(const AcpiSdtHeader* sdt, const char* expectedSig, size_t minLength) noexcept
    {
        if ((sdt == nullptr) || !matchesSig(sdt->signature, expectedSig, 4U)) {
            return false;
        }
        if ((sdt->length < minLength) || (sdt->length > kDmarMaxLength)) {
            return false;
        }
        return sumBytes(sdt, sdt->length) == 0U;
    }

    /// @brief Validate Device Scope sub-records and optionally capture `DRHD` endpoints.
    /// @param record Pointer to the parent `DRHD` or `RMRR` record.
    /// @param startOff Byte offset of the first Device Scope record.
    /// @param recLen Total byte length of the parent record.
    /// @param targetUnit Optional `DRHD` descriptor receiving endpoint entries.
    /// @return True when all Device Scope entries are well-formed.
    static bool parseDeviceScopes(
        const uint8_t* record, size_t startOff, uint16_t recLen, DrhdUnit* targetUnit) noexcept
    {
        size_t pos = startOff;
        while (pos < recLen) {
            if ((pos + 6U) > recLen) {
                return false;
            }
            const uint8_t scopeType = record[pos];
            const uint8_t scopeLen  = record[pos + 1U];
            if ((scopeLen < kDmarScopeMinLen) || ((scopeLen & 1U) != 0U) || ((pos + scopeLen) > recLen)) {
                return false;
            }
            const uint8_t dev = record[pos + 6U];
            const uint8_t fn  = record[pos + 7U];
            if ((targetUnit != nullptr) && (scopeType == kDmarScopePciEndpoint) && (scopeLen == kDmarScopeMinLen)
                && (dev < kVtdMaxPciDevices) && (fn < kVtdMaxPciFunctions)
                && (targetUnit->scopeDevCount < kMaxDrhdScopeDevs)) {
                DrhdDeviceScope& slot = targetUnit->scopeDevs[targetUnit->scopeDevCount++];
                slot.bus              = record[pos + 5U];
                slot.device           = dev;
                slot.function         = fn;
            }
            pos += scopeLen;
        }
        return true;
    }

    /// @brief Decode one `DRHD` record and validate its Device Scope list.
    /// @param record Pointer to the start of the `DRHD` record.
    /// @param recLen Byte length of the `DRHD` record.
    /// @param haw Host address width minus one from the `DMAR` header.
    /// @param outInfo Aggregated `DMAR` topology updated in place.
    /// @return True when the record and Device Scopes are valid.
    static bool parseDrhdRecord(const uint8_t* record, uint16_t recLen, uint8_t haw, DmarInfo& outInfo) noexcept
    {
        if (recLen < kDmarDrhdMinLen) {
            return false;
        }
        const uint8_t flags    = record[4U];
        const uint16_t segment = readUnaligned16(record + 6U);
        const uint64_t regBase = readUnaligned64(record + 8U);
        DrhdUnit* unitPtr      = nullptr;
        if ((regBase != 0ULL) && ((regBase & (victorios::mm::kPageSize4K - 1ULL)) == 0ULL)
            && (outInfo.unitCount < kMaxDmarUnits)) {
            DrhdUnit& unit    = outInfo.units[outInfo.unitCount++];
            unit.registerBase = regBase;
            unit.segment      = segment;
            unit.includePciAll
                = (static_cast<unsigned int>(flags) & static_cast<unsigned int>(kDmarDrhdIncludePciAll)) != 0U;
            unit.hostAddressWidth = haw;
            unitPtr               = &unit;
        }
        return parseDeviceScopes(record, kDmarDrhdMinLen, recLen, unitPtr);
    }

    /// @brief Validate and record one `RMRR` descriptor from the `DMAR` table.
    /// @param record Pointer to the start of the `RMRR` record.
    /// @param recLen Byte length of the `RMRR` record.
    /// @param outInfo Aggregated `DMAR` topology updated in place.
    /// @return True when the `RMRR` bounds and Device Scopes are valid.
    static bool parseRmrrRecord(const uint8_t* record, uint16_t recLen, DmarInfo& outInfo) noexcept
    {
        if (recLen < kDmarRmrrMinLen) {
            return false;
        }
        const uint16_t segment = readUnaligned16(record + 6U);
        const uint64_t base    = readUnaligned64(record + 8U);
        const uint64_t limit   = readUnaligned64(record + 16U);
        if (((base & (victorios::mm::kPageSize4K - 1ULL)) != 0ULL) || (base > limit)) {
            return false;
        }
        if (!parseDeviceScopes(record, kDmarRmrrMinLen, recLen, nullptr)) {
            return false;
        }
        if (outInfo.rmrrCount < kMaxDmarRmrrs) {
            RmrrRegion& rmrr  = outInfo.rmrrs[outInfo.rmrrCount++];
            rmrr.segment      = segment;
            rmrr.baseAddress  = base;
            rmrr.limitAddress = limit;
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
            if (actual[i] != expected[i]) {
                return false;
            }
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
        for (size_t i = 0U; i < len; ++i) {
            sum = static_cast<uint8_t>(sum + bytes[i]);
        }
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

    /// @brief Validate `[phys, phys + len)` when `Mem` exposes `readSpan`.
    /// @param phys Physical starting byte address.
    /// @param len Required contiguous byte length.
    /// @return Read-only virtual pointer, or nullptr on invalid range.
    static const void* readChecked(uint64_t phys, size_t len) noexcept
    {
        if ((phys == 0ULL) || (len == 0U) || ((phys + static_cast<uint64_t>(len)) < phys)) {
            return nullptr;
        }
        if constexpr (requires { Mem::readSpan(phys, len); }) {
            return Mem::readSpan(phys, len);
        } else {
            return Mem::readPtr(phys);
        }
    }

    /// @brief Search a validated `RSDT` or `XSDT` for the `"DMAR"` table address.
    /// @param sdtPhys Physical base address of the root `RSDT` or `XSDT`.
    /// @param isXsdt True for 64-bit `XSDT` entries, or false for 32-bit `RSDT` entries.
    /// @return Physical address of the `"DMAR"` table, or zero when absent.
    static uint64_t findDmarInSdt(uint64_t sdtPhys, bool isXsdt) noexcept
    {
        const auto* sdt = static_cast<const AcpiSdtHeader*>(readChecked(sdtPhys, sizeof(AcpiSdtHeader)));
        if (!validateSdtHeader(sdt, isXsdt ? "XSDT" : "RSDT", sizeof(AcpiSdtHeader))) {
            return 0ULL;
        }
        if (readChecked(sdtPhys, sdt->length) == nullptr) {
            return 0ULL;
        }
        const size_t entrySize    = isXsdt ? 8U : 4U;
        const size_t payloadBytes = static_cast<size_t>(sdt->length) - sizeof(AcpiSdtHeader);
        const size_t entryCount   = payloadBytes / entrySize;
        const auto* entries       = static_cast<const uint8_t*>(static_cast<const void*>(sdt)) + sizeof(AcpiSdtHeader);

        for (size_t i = 0U; i < entryCount; ++i) {
            const uint64_t childPhys = isXsdt ? readUnaligned64(entries + (i * 8U))
                                              : static_cast<uint64_t>(readUnaligned32(entries + (i * 4U)));
            if (childPhys == 0ULL) {
                continue;
            }
            const auto* child = static_cast<const AcpiSdtHeader*>(readChecked(childPhys, sizeof(AcpiSdtHeader)));
            if ((child != nullptr) && matchesSig(child->signature, "DMAR", 4U)) {
                return childPhys;
            }
        }
        return 0ULL;
    }
};

/// @brief Builder for Intel VT-d root, context, and second-level translation tables.
/// @tparam Backend Frame allocator satisfying `victorios::mm::PageFrameBackend`.
/// @satisfies VICTORIOS-SEC-IOMMU-001-01
template <victorios::mm::PageFrameBackend Backend> class VtdDomainTable {
public:
    /// @brief Construct a domain table builder bound to `backend`.
    /// @param backend Frame allocator used for VT-d table pages.
    explicit constexpr VtdDomainTable(Backend& backend) noexcept
        : m_backend(backend)
    {
    }

    /// @brief Allocate the root table and select the `AGAW`, domain ceiling, and coherency mode.
    /// @param awCode `kVtdAw39Bit` for 3-level or `kVtdAw48Bit` for 4-level tables.
    /// @param maxDomains Hardware `CAP.ND` domain limit (`2..65536`).
    /// @param coherent True when all `DRHD` units advertise `ECAP.C`.
    /// @return True when initialisation succeeds.
    /// @satisfies VICTORIOS-SEC-IOMMU-001-01
    bool initialize(uint8_t awCode, uint32_t maxDomains = 65536U, bool coherent = true) noexcept
    {
        if (((awCode != kVtdAw39Bit) && (awCode != kVtdAw48Bit)) || (maxDomains < 2U) || (maxDomains > 65536U)) {
            return false;
        }
        const uint64_t root = m_backend.allocateZeroedFrame();
        if (root == 0ULL) {
            return false;
        }
        m_rootTablePhys   = root;
        m_awCode          = awCode;
        m_maxDomains      = maxDomains;
        m_coherent        = coherent;
        m_cacheFlushCount = 0ULL;
        flushTableCache(m_backend.physToVirt(root), victorios::mm::kPageSize4K);
        return true;
    }

    /// @brief Allocate an empty `SLPT` root page for a new translation domain.
    /// @param domainId Non-zero hardware domain identifier within `CAP.ND`.
    /// @param outSlptRoot Output physical address of the allocated `SLPT` root.
    /// @return True when allocation succeeds.
    /// @satisfies VICTORIOS-SEC-IOMMU-001-01
    bool createDomain(uint16_t domainId, uint64_t& outSlptRoot) const noexcept
    {
        outSlptRoot = 0ULL;
        if ((m_rootTablePhys == 0ULL) || !isValidDomainId(domainId)) {
            return false;
        }
        const uint64_t root = m_backend.allocateZeroedFrame();
        if (root == 0ULL) {
            return false;
        }
        flushTableCache(m_backend.physToVirt(root), victorios::mm::kPageSize4K);
        outSlptRoot = root;
        return true;
    }

    /// @brief Map contiguous `IOVA` pages to physical `DMA` frames, rolling back on failure.
    /// @param slptRoot Physical base address of the domain `SLPT` root table.
    /// @param iovaBase Page-aligned starting `IOVA` address.
    /// @param physBase Page-aligned starting physical frame address.
    /// @param pageCount Positive count of 4 kB pages to map.
    /// @param writable True to allow device `DMA` writes, or false for read-only.
    /// @return True when every page maps without overflow or exhaustion.
    /// @satisfies VICTORIOS-SEC-IOMMU-001-01
    bool mapDmaRange(
        uint64_t slptRoot, uint64_t iovaBase, uint64_t physBase, size_t pageCount, bool writable) const noexcept
    {
        if (!isValidDmaRange(slptRoot, iovaBase, physBase, pageCount)) {
            return false;
        }
        const uint64_t leafFlags = kVtdSlRead | (writable ? kVtdSlWrite : 0ULL);
        for (size_t i = 0U; i < pageCount; ++i) {
            const uint64_t offset = static_cast<uint64_t>(i) * victorios::mm::kPageSize4K;
            if (!mapSinglePage(slptRoot, iovaBase + offset, physBase + offset, leafFlags)) {
                if (i > 0U) {
                    // misra-cpp23-exempt: MISRA-M23-039 (best-effort-cleanup) - rollback partial DMA mapping
                    (void)unmapDmaRange(slptRoot, iovaBase, i);
                }
                return false;
            }
        }
        return true;
    }

    /// @brief Clear leaf translations for `pageCount` contiguous `IOVA` pages.
    /// @param slptRoot Physical base address of the domain `SLPT` root table.
    /// @param iovaBase Page-aligned starting `IOVA` address.
    /// @param pageCount Positive count of 4 kB pages to unmap.
    /// @return True when the range parameters were valid.
    /// @satisfies VICTORIOS-SEC-IOMMU-001-01
    bool unmapDmaRange(uint64_t slptRoot, uint64_t iovaBase, size_t pageCount) const noexcept
    {
        if ((m_rootTablePhys == 0ULL) || (slptRoot == 0ULL) || (iovaBase == 0ULL) || (pageCount == 0U)) {
            return false;
        }
        constexpr uint64_t kPageMask = victorios::mm::kPageSize4K - 1ULL;
        if (((slptRoot & ~kVtdAddrMask) != 0ULL) || ((iovaBase & kPageMask) != 0ULL)
            || (pageCount > (UINT64_MAX / victorios::mm::kPageSize4K))) {
            return false;
        }
        const uint64_t spanBytes = static_cast<uint64_t>(pageCount) * victorios::mm::kPageSize4K;
        const uint64_t maxIova   = maxIovaForAw();
        if ((iovaBase >= maxIova) || (spanBytes > (maxIova - iovaBase))) {
            return false;
        }
        for (size_t i = 0U; i < pageCount; ++i) {
            clearSinglePage(slptRoot, iovaBase + (static_cast<uint64_t>(i) * victorios::mm::kPageSize4K));
        }
        return true;
    }

    /// @brief Translate an `IOVA` through `slptRoot` into a physical frame and flags.
    /// @param slptRoot Physical base address of the domain `SLPT` root table.
    /// @param iova Target `IOVA` address.
    /// @param outPhys Output mapped 4 kB physical frame base address.
    /// @param outFlags Output second-level permission bits.
    /// @return True when every translation level grants access and resolves a leaf.
    /// @satisfies VICTORIOS-SEC-IOMMU-001-01
    bool translateDma(uint64_t slptRoot, uint64_t iova, uint64_t& outPhys, uint64_t& outFlags) const noexcept
    {
        outPhys  = 0ULL;
        outFlags = 0ULL;
        if ((m_rootTablePhys == 0ULL) || (slptRoot == 0ULL) || ((slptRoot & ~kVtdAddrMask) != 0ULL)) {
            return false;
        }
        if (iova >= maxIovaForAw()) {
            return false;
        }
        uint64_t tablePhys  = slptRoot;
        const size_t levels = levelCount();
        for (size_t lvl = levels; lvl > 0U; --lvl) {
            const auto* table = static_cast<const uint64_t*>(m_backend.physToVirt(tablePhys));
            if (table == nullptr) {
                return false;
            }
            const uint32_t shift = static_cast<uint32_t>(12U + ((lvl - 1U) * 9U));
            const size_t idx     = static_cast<size_t>((iova >> shift) & 0x1FFULL);
            const uint64_t entry = table[idx];
            if ((entry & kVtdSlRead) == 0ULL) {
                return false;
            }
            if (lvl == 1U) {
                outPhys  = entry & kVtdAddrMask;
                outFlags = entry & (kVtdSlRead | kVtdSlWrite);
                return true;
            }
            tablePhys = entry & kVtdAddrMask;
            if (tablePhys == 0ULL) {
                return false;
            }
        }
        return false;
    }

    /// @brief Bind a `PCI` bus, device, and function to a translation domain.
    /// @param bus `PCI` bus number.
    /// @param device `PCI` device slot (`0..31`).
    /// @param function `PCI` function number (`0..7`).
    /// @param domainId Non-zero hardware domain identifier within `CAP.ND`.
    /// @param slptRoot Page-aligned physical base of the domain `SLPT` root table.
    /// @return True when the context entry binds cleanly.
    /// @satisfies VICTORIOS-SEC-IOMMU-001-01
    bool attachDevice(
        uint8_t bus, uint8_t device, uint8_t function, uint16_t domainId, uint64_t slptRoot) const noexcept
    {
        if ((m_rootTablePhys == 0ULL) || (device >= kVtdMaxPciDevices) || (function >= kVtdMaxPciFunctions)
            || !isValidDomainId(domainId) || (slptRoot == 0ULL) || ((slptRoot & ~kVtdAddrMask) != 0ULL)) {
            return false;
        }
        auto* rootTable = static_cast<VtdRootEntry*>(m_backend.physToVirt(m_rootTablePhys));
        if (rootTable == nullptr) {
            return false;
        }
        VtdRootEntry& rootEntry = rootTable[bus];
        uint64_t ctxTablePhys   = 0ULL;
        if ((rootEntry.lo & kVtdEntryPresent) == 0ULL) {
            ctxTablePhys = m_backend.allocateZeroedFrame();
            if (ctxTablePhys == 0ULL) {
                return false;
            }
            flushTableCache(m_backend.physToVirt(ctxTablePhys), victorios::mm::kPageSize4K);
            rootEntry.hi = 0ULL;
            rootEntry.lo = (ctxTablePhys & kVtdAddrMask) | kVtdEntryPresent;
            flushTableCache(&rootEntry, sizeof(rootEntry));
        } else {
            ctxTablePhys = rootEntry.lo & kVtdAddrMask;
        }
        auto* ctxTable = static_cast<VtdContextEntry*>(m_backend.physToVirt(ctxTablePhys));
        if (ctxTable == nullptr) {
            return false;
        }
        const size_t devfn = (static_cast<size_t>(device) << 3U) | static_cast<size_t>(function);
        ctxTable[devfn].hi = (static_cast<uint64_t>(domainId) << 8U) | static_cast<uint64_t>(m_awCode);
        ctxTable[devfn].lo = (slptRoot & kVtdAddrMask) | kVtdEntryPresent;
        flushTableCache(&ctxTable[devfn], sizeof(VtdContextEntry));
        return true;
    }

    /// @brief Detach a `PCI` function by clearing its VT-d context entry.
    /// @param bus `PCI` bus number.
    /// @param device `PCI` device slot (`0..31`).
    /// @param function `PCI` function number (`0..7`).
    /// @return True when an active context entry was cleared.
    /// @satisfies VICTORIOS-SEC-IOMMU-001-01
    bool detachDevice(uint8_t bus, uint8_t device, uint8_t function) const noexcept
    {
        if ((m_rootTablePhys == 0ULL) || (device >= kVtdMaxPciDevices) || (function >= kVtdMaxPciFunctions)) {
            return false;
        }
        const auto* rootTable = static_cast<const VtdRootEntry*>(m_backend.physToVirt(m_rootTablePhys));
        if ((rootTable == nullptr) || ((rootTable[bus].lo & kVtdEntryPresent) == 0ULL)) {
            return false;
        }
        auto* ctxTable = static_cast<VtdContextEntry*>(m_backend.physToVirt(rootTable[bus].lo & kVtdAddrMask));
        if (ctxTable == nullptr) {
            return false;
        }
        const size_t devfn = (static_cast<size_t>(device) << 3U) | static_cast<size_t>(function);
        if ((ctxTable[devfn].lo & kVtdEntryPresent) == 0ULL) {
            return false;
        }
        ctxTable[devfn].lo = 0ULL;
        ctxTable[devfn].hi = 0ULL;
        flushTableCache(&ctxTable[devfn], sizeof(VtdContextEntry));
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
        if ((m_rootTablePhys == 0ULL) || (device >= kVtdMaxPciDevices) || (function >= kVtdMaxPciFunctions)) {
            return false;
        }
        const auto* rootTable = static_cast<const VtdRootEntry*>(m_backend.physToVirt(m_rootTablePhys));
        if ((rootTable == nullptr) || ((rootTable[bus].lo & kVtdEntryPresent) == 0ULL)) {
            return false;
        }
        const uint64_t ctxTablePhys = rootTable[bus].lo & kVtdAddrMask;
        const auto* ctxTable        = static_cast<const VtdContextEntry*>(m_backend.physToVirt(ctxTablePhys));
        if (ctxTable == nullptr) {
            return false;
        }
        const size_t devfn = (static_cast<size_t>(device) << 3U) | static_cast<size_t>(function);
        if ((ctxTable[devfn].lo & kVtdEntryPresent) == 0ULL) {
            return false;
        }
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

    /// @brief Return the configured hardware domain limit (`CAP.ND`).
    /// @return Maximum domain count (`2..65536`).
    uint32_t maxDomains() const noexcept
    {
        return m_maxDomains;
    }

    /// @brief Return the count of non-coherent cache-line flushes performed.
    /// @return Number of `flushTableCache()` calls issued while non-coherent.
    uint64_t cacheFlushCount() const noexcept
    {
        return m_cacheFlushCount;
    }

private:
    /// @brief Check whether `domainId` fits inside the active `CAP.ND` ceiling.
    /// @param domainId Candidate domain identifier.
    /// @return True when `1 <= domainId < m_maxDomains`.
    bool isValidDomainId(uint16_t domainId) const noexcept
    {
        return (domainId > 0U) && (static_cast<uint32_t>(domainId) < m_maxDomains);
    }

    /// @brief Flush modified VT-d table lines when hardware walks are non-coherent.
    /// @param ptr Pointer to modified table bytes.
    /// @param bytes Byte length to flush.
    void flushTableCache(const void* ptr, size_t bytes) const noexcept
    {
        if (m_coherent || (ptr == nullptr) || (bytes == 0U)) {
            return;
        }
        ++m_cacheFlushCount;
#if defined(__x86_64__)
        const auto* baseBytes = static_cast<const uint8_t*>(ptr);
        for (size_t off = 0U; off < bytes; off += 64U) {
            asm volatile("clflush (%0)" : : "r"(baseBytes + off) : "memory");
        }
        asm volatile("sfence" : : : "memory");
#endif
    }

    /// @brief Validate alignment, non-zero bounds, and overflow safety for a `DMA` range.
    /// @param slptRoot Physical base address of the domain `SLPT` root table.
    /// @param iovaBase Page-aligned starting `IOVA` address.
    /// @param physBase Page-aligned starting physical frame address.
    /// @param pageCount Positive count of 4 kB pages to map.
    /// @return True when all addresses are aligned and within hardware bounds.
    bool isValidDmaRange(uint64_t slptRoot, uint64_t iovaBase, uint64_t physBase, size_t pageCount) const noexcept
    {
        if ((m_rootTablePhys == 0ULL) || (slptRoot == 0ULL) || (iovaBase == 0ULL) || (physBase == 0ULL)
            || (pageCount == 0U)) {
            return false;
        }
        constexpr uint64_t kPageMask = victorios::mm::kPageSize4K - 1ULL;
        if (((slptRoot & ~kVtdAddrMask) != 0ULL) || ((iovaBase & kPageMask) != 0ULL)
            || ((physBase & kPageMask) != 0ULL)) {
            return false;
        }
        if (pageCount > (UINT64_MAX / victorios::mm::kPageSize4K)) {
            return false;
        }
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
            if (table == nullptr) {
                return false;
            }
            const uint32_t shift = static_cast<uint32_t>(12U + ((lvl - 1U) * 9U));
            const size_t idx     = static_cast<size_t>((iova >> shift) & 0x1FFULL);
            if (lvl == 1U) {
                table[idx] = (physAddr & kVtdAddrMask) | leafFlags;
                flushTableCache(&table[idx], sizeof(uint64_t));
                return true;
            }
            if ((table[idx] & kVtdSlRead) == 0ULL) {
                const uint64_t nextPhys = m_backend.allocateZeroedFrame();
                if (nextPhys == 0ULL) {
                    return false;
                }
                flushTableCache(m_backend.physToVirt(nextPhys), victorios::mm::kPageSize4K);
                table[idx] = (nextPhys & kVtdAddrMask) | kVtdSlRead | kVtdSlWrite;
                flushTableCache(&table[idx], sizeof(uint64_t));
            }
            tablePhys = table[idx] & kVtdAddrMask;
        }
        return false;
    }

    /// @brief Clear one 4 kB `IOVA` leaf translation when present.
    /// @param slptRoot Physical base address of the domain `SLPT` root table.
    /// @param iova Page-aligned `IOVA` address.
    void clearSinglePage(uint64_t slptRoot, uint64_t iova) const noexcept
    {
        uint64_t tablePhys  = slptRoot;
        const size_t levels = levelCount();
        for (size_t lvl = levels; lvl > 0U; --lvl) {
            auto* table = static_cast<uint64_t*>(m_backend.physToVirt(tablePhys));
            if (table == nullptr) {
                return;
            }
            const uint32_t shift = static_cast<uint32_t>(12U + ((lvl - 1U) * 9U));
            const size_t idx     = static_cast<size_t>((iova >> shift) & 0x1FFULL);
            if (lvl == 1U) {
                table[idx] = 0ULL;
                flushTableCache(&table[idx], sizeof(uint64_t));
                return;
            }
            if ((table[idx] & kVtdSlRead) == 0ULL) {
                return;
            }
            tablePhys = table[idx] & kVtdAddrMask;
        }
    }

    /// @brief Physical frame allocator backend.
    Backend& m_backend;
    /// @brief Physical base address of the 4 kB VT-d root table.
    uint64_t m_rootTablePhys { 0ULL };
    /// @brief Selected `AGAW` encoding (`kVtdAw39Bit` or `kVtdAw48Bit`).
    uint8_t m_awCode { 0U };
    /// @brief Hardware domain limit decoded from `CAP.ND`.
    uint32_t m_maxDomains { 65536U };
    /// @brief True when page-table walks are hardware-coherent (`ECAP.C`).
    bool m_coherent { true };
    /// @brief Count of cache-line flushes issued while non-coherent.
    mutable uint64_t m_cacheFlushCount { 0ULL };
};

} // namespace victorios::hal
