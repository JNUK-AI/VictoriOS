#pragma once

#include "victorios/hal/LocalApic.hpp"
#include "victorios/mm/PageTable.hpp"

#include <stddef.h>
#include <stdint.h>

/// @brief Hardware Abstraction Layer (`HAL`) drivers and table parsers.
namespace victorios::hal {

/// @brief Maximum `DRHD` remapping units stored in `DmarInfo`.
inline constexpr size_t kMaxDmarUnits = 4U;

/// @brief Maximum endpoint Device Scope entries retained per `DRHD` unit.
inline constexpr size_t kMaxDrhdScopeDevs = 8U;

/// @brief Maximum Reserved Memory Region Reporting (`RMRR`) records stored in `DmarInfo`.
inline constexpr size_t kMaxDmarRmrrs = 8U;

/// @brief `ACPI` `DMAR` structure type code for a `DRHD` hardware unit.
inline constexpr uint16_t kDmarTypeDrhd = 0U;

/// @brief `ACPI` `DMAR` structure type code for an `RMRR` record.
inline constexpr uint16_t kDmarTypeRmrr = 1U;

/// @brief `DRHD` flag bit indicating the unit covers all remaining `PCI` devices.
inline constexpr uint8_t kDmarDrhdIncludePciAll = static_cast<unsigned char>(1U << 0U);

/// @brief Minimum byte size of an `ACPI` `DMAR` `DRHD` entry.
inline constexpr uint16_t kDmarDrhdMinLen = 16U;

/// @brief Minimum byte size of an `ACPI` `DMAR` `RMRR` entry.
inline constexpr uint16_t kDmarRmrrMinLen = 24U;

/// @brief `ACPI` `DMAR` Device Scope type for a `PCI` endpoint device.
inline constexpr uint8_t kDmarScopePciEndpoint = 1U;

/// @brief Minimum byte size of a `DMAR` Device Scope entry carrying one path pair.
inline constexpr uint8_t kDmarScopeMinLen = 8U;

/// @brief `ACPI` `DMAR` maximum accepted table byte length.
inline constexpr uint32_t kDmarMaxLength = 65536U;

/// @brief Second-level page-table entry bit granting `DMA` read access.
inline constexpr uint64_t kVtdSlRead = 1ULL << 0U;

/// @brief Second-level page-table entry bit granting `DMA` write access.
inline constexpr uint64_t kVtdSlWrite = 1ULL << 1U;

/// @brief Root and context entry present bit.
inline constexpr uint64_t kVtdEntryPresent = 1ULL << 0U;

/// @brief Number of entries in one 4 kB VT-d root, context, or `SLPT` page.
inline constexpr size_t kVtdRootEntries = 256U;

/// @brief Number of 64-bit entries in one 4 kB `SLPT` table page.
inline constexpr size_t kVtdSlptEntries = 512U;

/// @brief Maximum supported `PCI` device slot index.
inline constexpr uint8_t kVtdMaxPciDevices = 32U;

/// @brief Maximum supported `PCI` function index.
inline constexpr uint8_t kVtdMaxPciFunctions = 8U;

/// @brief Number of 4 kB pages mapped per Intel VT-d `DRHD` register aperture (`16 kB`).
inline constexpr size_t kVtdMmioPages = 4U;

/// @brief Byte size of one mapped Intel VT-d `DRHD` register aperture (`16 kB`).
inline constexpr uint32_t kVtdMmioWindowBytes = static_cast<uint32_t>(kVtdMmioPages * victorios::mm::kPageSize4K);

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

/// @brief Intel VT-d register offset for the interrupt remapping table address (`IRTA_REG`).
inline constexpr uint32_t kVtdRegIrta = 0xB8U;

/// @brief Mask applied to `GSTS_REG` before writing `GCMD_REG` (Intel VT-d Sec. 10.4.4).
inline constexpr uint32_t kVtdGstsMask = 0x96FFFFFFU;

/// @brief `GCMD_REG`/`GSTS_REG` bit enabling `DMA` translation (`TE`).
inline constexpr uint32_t kVtdGcmdTe = 1U << 31U;

/// @brief `GCMD_REG`/`GSTS_REG` bit latching the root table pointer (`SRTP`).
inline constexpr uint32_t kVtdGcmdSrtp = 1U << 30U;

/// @brief `GCMD_REG`/`GSTS_REG` bit enabling interrupt remapping (`IRE`).
inline constexpr uint32_t kVtdGcmdIre = 1U << 25U;

/// @brief `GCMD_REG`/`GSTS_REG` bit latching the interrupt remapping table pointer (`SIRTP`).
inline constexpr uint32_t kVtdGcmdSirtp = 1U << 24U;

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

/// @brief `ECAP_REG` bit indicating hardware page-walk coherency (`C`).
inline constexpr uint64_t kVtdEcapCoherent = 1ULL << 0U;

/// @brief `ECAP_REG` bit indicating interrupt remapping hardware support (`IR`).
inline constexpr uint64_t kVtdEcapIr = 1ULL << 3U;

/// @brief Compact `SAGAW` bitmask bit for 39-bit 3-level tables.
inline constexpr uint8_t kVtdSagawMask39 = 1U;

/// @brief Compact `SAGAW` bitmask bit for 48-bit 4-level tables.
inline constexpr uint8_t kVtdSagawMask48 = 2U;

/// @brief `FSTS_REG` bitmask covering primary fault overflow and pending fault bits.
inline constexpr uint32_t kVtdFstsPendingMask = 0x03U;

/// @brief `AGAW` context entry encoding for 39-bit 3-level `SLPT`.
inline constexpr uint8_t kVtdAw39Bit = 1U;

/// @brief `AGAW` context entry encoding for 48-bit 4-level `SLPT`.
inline constexpr uint8_t kVtdAw48Bit = 2U;

/// @brief Mask extracting a 4 kB-aligned physical address from VT-d entries.
inline constexpr uint64_t kVtdAddrMask = 0x000FFFFFFFFFF000ULL;

/// @brief Maximum polling iterations for VT-d hardware command completion.
inline constexpr uint32_t kVtdPollLimit = 100000U;

/// @brief Maximum supported `IRTA_REG` table-size order (`2^(order + 1)` entries).
inline constexpr uint8_t kVtdMaxIrtaOrder = 15U;

/// @brief Intel VT-d 128-bit Interrupt Remapping Table Entry (`IRTE`).
/// @satisfies VICTORIOS-SEC-IOMMU-001-02
struct [[gnu::packed]] VtdIrte {
    /// @brief Low 64-bit word holding present, trigger mode, vector, and destination.
    uint64_t lo { 0ULL };
    /// @brief High 64-bit word holding source validation fields.
    uint64_t hi { 0ULL };
};

static_assert(sizeof(VtdIrte) == 16U, "VtdIrte must be 16 bytes");

/// @brief Build a fixed-delivery xAPIC `IRTE` targeting `destLapicId` and `vector`.
/// @param vector Interrupt vector routed to the destination local `APIC`.
/// @param destLapicId Target 8-bit xAPIC destination identifier.
/// @param levelTriggered True for level-triggered delivery, or false for edge-triggered delivery.
/// @return Initialised `VtdIrte` entry with present bit set.
/// @satisfies VICTORIOS-SEC-IOMMU-001-02
constexpr VtdIrte makeXapicIrte(uint8_t vector, uint8_t destLapicId, bool levelTriggered) noexcept
{
    const uint64_t triggerBit = levelTriggered ? (1ULL << 4U) : 0ULL;
    const uint64_t lo
        = 1ULL | triggerBit | (static_cast<uint64_t>(vector) << 16U) | (static_cast<uint64_t>(destLapicId) << 40U);
    return VtdIrte { lo, 0ULL };
}

/// @brief Output capability intersection aggregated across all discovered `DRHD` units.
/// @satisfies VICTORIOS-SEC-IOMMU-001-02
struct VtdCommonCaps {
    /// @brief Selected common `AGAW` code (`kVtdAw39Bit` or `kVtdAw48Bit`).
    uint8_t awCode { 0U };
    /// @brief Minimum domain count supported across all probed units.
    uint32_t maxDomains { 0U };
    /// @brief True only when every probed unit sets `ECAP.C`.
    bool allCoherent { false };
    /// @brief True only when every probed unit sets `ECAP.IR`.
    bool allSupportIr { false };
};

/// @brief 16-byte Intel VT-d root table entry mapping one `PCI` bus to a context table.
/// @satisfies VICTORIOS-SEC-IOMMU-001-02
struct VtdRootEntry {
    /// @brief Low 64-bit word holding present bit and context-table physical address.
    uint64_t lo { 0ULL };
    /// @brief High 64-bit reserved word.
    uint64_t hi { 0ULL };
};

static_assert(sizeof(VtdRootEntry) == 16U, "VtdRootEntry must be 16 bytes");

/// @brief 16-byte Intel VT-d context table entry binding one `PCI` function to a domain.
/// @satisfies VICTORIOS-SEC-IOMMU-001-02
struct VtdContextEntry {
    /// @brief Low 64-bit word holding present bit and `SLPT` root physical address.
    uint64_t lo { 0ULL };
    /// @brief High 64-bit word holding `AGAW` encoding and domain identifier.
    uint64_t hi { 0ULL };
};

static_assert(sizeof(VtdContextEntry) == 16U, "VtdContextEntry must be 16 bytes");

/// @brief Endpoint device scope entry parsed from a `DRHD` record.
/// @satisfies VICTORIOS-SEC-IOMMU-001-02
struct DrhdDeviceScope {
    /// @brief `PCI` bus number of the endpoint device.
    uint8_t bus { 0U };
    /// @brief `PCI` device slot number (`0..31`).
    uint8_t device { 0U };
    /// @brief `PCI` function number (`0..7`).
    uint8_t function { 0U };
};

/// @brief Reserved memory range parsed from an `ACPI` `DMAR` `RMRR` record.
/// @satisfies VICTORIOS-SEC-IOMMU-001-02
struct RmrrRegion {
    /// @brief `PCI` segment group associated with this reservation.
    uint16_t segment { 0U };
    /// @brief Page-aligned inclusive starting physical address.
    uint64_t baseAddress { 0ULL };
    /// @brief Inclusive ending physical address (`>= baseAddress`).
    uint64_t limitAddress { 0ULL };
};

/// @brief Discovered `DRHD` hardware remapping unit from `ACPI` `DMAR`.
/// @satisfies VICTORIOS-SEC-IOMMU-001-02
struct DrhdUnit {
    /// @brief Page-aligned physical `MMIO` base address of the VT-d unit.
    uint64_t registerBase { 0ULL };
    /// @brief `PCI` segment group number covered by this unit.
    uint16_t segment { 0U };
    /// @brief True when the unit sets the `INCLUDE_PCI_ALL` flag.
    bool includePciAll { false };
    /// @brief Host address width minus one copied from the `DMAR` header.
    uint8_t hostAddressWidth { 0U };
    /// @brief Parsed endpoint Device Scope descriptors attached to this unit.
    DrhdDeviceScope scopeDevs[kMaxDrhdScopeDevs] {};
    /// @brief Number of valid entries in `scopeDevs`.
    size_t scopeDevCount { 0U };
};

/// @brief Aggregated `DRHD` and `RMRR` topology parsed from the `ACPI` `DMAR` table.
/// @satisfies VICTORIOS-SEC-IOMMU-001-02
struct DmarInfo {
    /// @brief Parsed `DRHD` unit descriptors.
    DrhdUnit units[kMaxDmarUnits] {};
    /// @brief Count of valid descriptors stored in `units`.
    size_t unitCount { 0U };
    /// @brief Parsed `RMRR` descriptors.
    RmrrRegion rmrrs[kMaxDmarRmrrs] {};
    /// @brief Count of valid descriptors stored in `rmrrs`.
    size_t rmrrCount { 0U };
    /// @brief Host address width minus one reported by the `DMAR` header.
    uint8_t hostAddressWidth { 0U };
};

/// @brief Concept-parameterized Intel VT-d hardware register controller.
/// @tparam Mmio Register access backend satisfying `Mmio64Device`.
/// @satisfies VICTORIOS-SEC-IOMMU-001-03
template <Mmio64Device Mmio> class IommuVtd {
public:
    /// @brief Probe VT-d capability registers within a `16 kB` mapped aperture.
    /// @param mmioBase Mapped virtual base address of the VT-d register window.
    /// @return True when supported `SAGAW`, valid `CAP.ND`, and bounded `IOTLB` offset exist.
    /// @satisfies VICTORIOS-SEC-IOMMU-001-03
    bool probe(uintptr_t mmioBase) noexcept
    {
        resetState();
        if (mmioBase == 0U) {
            return false;
        }
        const uint64_t cap  = Mmio::read64(mmioBase, kVtdRegCap);
        const uint64_t ecap = Mmio::read64(mmioBase, kVtdRegEcap);

        uint8_t sagawMask = 0U;
        if ((cap & kVtdCapSagaw39) != 0ULL) {
            sagawMask = static_cast<uint8_t>(
                static_cast<unsigned int>(sagawMask) | static_cast<unsigned int>(kVtdSagawMask39));
        }
        if ((cap & kVtdCapSagaw48) != 0ULL) {
            sagawMask = static_cast<uint8_t>(
                static_cast<unsigned int>(sagawMask) | static_cast<unsigned int>(kVtdSagawMask48));
        }
        if (sagawMask == 0U) {
            return false;
        }
        const uint8_t nd = static_cast<uint8_t>(cap & 0x7ULL);
        if (nd >= 7U) {
            return false;
        }
        const uint32_t iotlbOffset = static_cast<uint32_t>(((ecap >> 8U) & 0x3FFULL) * 16ULL);
        if ((iotlbOffset == 0U) || (iotlbOffset + 0x10U > kVtdMmioWindowBytes)) {
            return false;
        }

        m_mmioBase    = mmioBase;
        m_sagawMask   = sagawMask;
        m_awCode      = ((static_cast<unsigned int>(sagawMask) & static_cast<unsigned int>(kVtdSagawMask48)) != 0U)
            ? kVtdAw48Bit
            : kVtdAw39Bit;
        m_maxDomains  = 1U << static_cast<unsigned int>(4U + (2U * nd));
        m_iotlbOffset = iotlbOffset;
        m_coherent    = (ecap & kVtdEcapCoherent) != 0ULL;
        m_supportsIr  = (ecap & kVtdEcapIr) != 0ULL;
        return true;
    }

    /// @brief Program `RTADDR_REG` and latch it via `GCMD_REG.SRTP`.
    /// @param rootTablePhys Non-zero 4 kB-aligned physical address of the root table.
    /// @return True when hardware acknowledges `SRTP` inside `kVtdPollLimit`.
    /// @satisfies VICTORIOS-SEC-IOMMU-001-03
    bool setRootTable(uint64_t rootTablePhys) const noexcept
    {
        if ((m_mmioBase == 0U) || (rootTablePhys == 0ULL) || ((rootTablePhys & ~kVtdAddrMask) != 0ULL)) {
            return false;
        }
        Mmio::write64(m_mmioBase, kVtdRegRtaddr, rootTablePhys & kVtdAddrMask);
        const uint32_t status = Mmio::read32(m_mmioBase, kVtdRegGsts) & kVtdGstsMask;
        Mmio::write32(m_mmioBase, kVtdRegGcmd, status | kVtdGcmdSrtp);
        return pollStatusSet(kVtdRegGsts, kVtdGcmdSrtp);
    }

    /// @brief Issue global context-cache and `IOTLB` invalidations.
    /// @return True when both invalidation commands complete inside `kVtdPollLimit`.
    /// @satisfies VICTORIOS-SEC-IOMMU-001-03
    bool invalidateGlobal() const noexcept
    {
        if ((m_mmioBase == 0U) || (m_iotlbOffset == 0U)) {
            return false;
        }
        Mmio::write64(m_mmioBase, kVtdRegCcmd, kVtdCcmdIcc | kVtdCcmdCirgGlobal);
        if (!pollMaskClear64(kVtdRegCcmd, kVtdCcmdIcc)) {
            return false;
        }
        const uint32_t iotlbReg = m_iotlbOffset + 0x08U;
        Mmio::write64(m_mmioBase, iotlbReg, kVtdIotlbIvt | kVtdIotlbIirgGlobal | kVtdIotlbDr | kVtdIotlbDw);
        return pollMaskClear64(iotlbReg, kVtdIotlbIvt);
    }

    /// @brief Enable VT-d `DMA` translation by asserting `GCMD_REG.TE`.
    /// @return True when hardware acknowledges `TE` inside `kVtdPollLimit`.
    /// @satisfies VICTORIOS-SEC-IOMMU-001-03
    bool enableTranslation() const noexcept
    {
        if (m_mmioBase == 0U) {
            return false;
        }
        const uint32_t status = Mmio::read32(m_mmioBase, kVtdRegGsts) & kVtdGstsMask;
        Mmio::write32(m_mmioBase, kVtdRegGcmd, status | kVtdGcmdTe);
        return pollStatusSet(kVtdRegGsts, kVtdGcmdTe);
    }

    /// @brief Program `IRTA_REG`, latch `SIRTP`, and enable interrupt remapping via `IRE`.
    /// @param irTablePhys Non-zero 4 kB-aligned physical address of the interrupt remapping table.
    /// @param sizeOrder Table size order `S` where entry count equals `2^(S + 1)`.
    /// @return True when unsupported (no-op) or hardware acknowledges `SIRTP` and `IRE`.
    /// @satisfies VICTORIOS-SEC-IOMMU-001-03
    bool enableInterruptRemapping(uint64_t irTablePhys, uint8_t sizeOrder = 7U) const noexcept
    {
        if (m_mmioBase == 0U) {
            return false;
        }
        if (!m_supportsIr) {
            return true;
        }
        if ((irTablePhys == 0ULL) || ((irTablePhys & ~kVtdAddrMask) != 0ULL) || (sizeOrder > kVtdMaxIrtaOrder)) {
            return false;
        }
        Mmio::write64(m_mmioBase, kVtdRegIrta, (irTablePhys & kVtdAddrMask) | static_cast<uint64_t>(sizeOrder));
        const uint32_t status0 = Mmio::read32(m_mmioBase, kVtdRegGsts) & kVtdGstsMask;
        Mmio::write32(m_mmioBase, kVtdRegGcmd, status0 | kVtdGcmdSirtp);
        if (!pollStatusSet(kVtdRegGsts, kVtdGcmdSirtp)) {
            return false;
        }
        const uint32_t status1 = Mmio::read32(m_mmioBase, kVtdRegGsts) & kVtdGstsMask;
        Mmio::write32(m_mmioBase, kVtdRegGcmd, status1 | kVtdGcmdIre);
        return pollStatusSet(kVtdRegGsts, kVtdGcmdIre);
    }

    /// @brief Intersect `SAGAW`, domain limit, coherency, and interrupt remapping across probed units.
    /// @param units Array of probed `IommuVtd` instances.
    /// @param count Number of valid elements in `units`.
    /// @param outCaps Receives intersected common capability parameters on success.
    /// @return True when at least one valid unit exists with a non-empty `SAGAW` intersection.
    /// @satisfies VICTORIOS-SEC-IOMMU-001-03
    static bool intersectCapabilities(const IommuVtd* units, size_t count, VtdCommonCaps& outCaps) noexcept
    {
        outCaps = VtdCommonCaps {};
        if ((units == nullptr) || (count == 0U)) {
            return false;
        }
        uint8_t commonSagaw = static_cast<uint8_t>(
            static_cast<unsigned int>(kVtdSagawMask39) | static_cast<unsigned int>(kVtdSagawMask48));
        uint32_t minDomains = 65536U;
        bool allCoherent    = true;
        bool allIr          = true;
        for (size_t i = 0U; i < count; ++i) {
            if (units[i].m_mmioBase == 0U) {
                return false;
            }
            commonSagaw = static_cast<uint8_t>(
                static_cast<unsigned int>(commonSagaw) & static_cast<unsigned int>(units[i].m_sagawMask));
            if (units[i].m_maxDomains < minDomains) {
                minDomains = units[i].m_maxDomains;
            }
            allCoherent = allCoherent && units[i].m_coherent;
            allIr       = allIr && units[i].m_supportsIr;
        }
        if (commonSagaw == 0U) {
            return false;
        }
        outCaps.awCode = ((static_cast<unsigned int>(commonSagaw) & static_cast<unsigned int>(kVtdSagawMask48)) != 0U)
            ? kVtdAw48Bit
            : kVtdAw39Bit;
        outCaps.maxDomains   = minDomains;
        outCaps.allCoherent  = allCoherent;
        outCaps.allSupportIr = allIr;
        return true;
    }

    /// @brief Check whether the VT-d unit reports a pending or overflowed fault.
    /// @return True when `FSTS_REG` has `PFO` or `PPF` set.
    bool hasPendingFault() const noexcept
    {
        if (m_mmioBase == 0U) {
            return false;
        }
        return (Mmio::read32(m_mmioBase, kVtdRegFsts) & kVtdFstsPendingMask) != 0U;
    }

    /// @brief Return the selected `AGAW` code discovered by `probe()`.
    /// @return `kVtdAw39Bit`, `kVtdAw48Bit`, or zero when unprobed.
    uint8_t addressWidthCode() const noexcept
    {
        return m_awCode;
    }

    /// @brief Return the compact `SAGAW` bitmask discovered by `probe()`.
    /// @return Combination of `kVtdSagawMask39` and `kVtdSagawMask48`.
    uint8_t sagawMask() const noexcept
    {
        return m_sagawMask;
    }

    /// @brief Return the decoded `CAP.ND` domain limit.
    /// @return Maximum domain count (`16..65536`), or zero when unprobed.
    uint32_t maxDomains() const noexcept
    {
        return m_maxDomains;
    }

    /// @brief Return true when hardware advertises coherent page-table walks (`ECAP.C`).
    /// @return True when cache flushes are unnecessary for VT-d tables.
    bool isCoherent() const noexcept
    {
        return m_coherent;
    }

    /// @brief Return true when hardware advertises interrupt remapping (`ECAP.IR`).
    /// @return True when `enableInterruptRemapping()` programs `IRTA_REG`.
    bool supportsInterruptRemapping() const noexcept
    {
        return m_supportsIr;
    }

    /// @brief Return the `IOTLB` register block byte offset discovered by `probe()`.
    /// @return Byte offset inside the VT-d `16 kB` aperture, or zero when unprobed.
    uint32_t iotlbOffset() const noexcept
    {
        return m_iotlbOffset;
    }

private:
    /// @brief Clear cached capability and register state before probing.
    void resetState() noexcept
    {
        m_mmioBase    = 0U;
        m_awCode      = 0U;
        m_sagawMask   = 0U;
        m_maxDomains  = 0U;
        m_iotlbOffset = 0U;
        m_coherent    = false;
        m_supportsIr  = false;
    }

    /// @brief Poll a 32-bit register until every bit in `mask` reads set.
    /// @param offset Register byte offset.
    /// @param mask Bitmask that must read set.
    /// @return True when `mask` sets within `kVtdPollLimit` reads.
    bool pollStatusSet(uint32_t offset, uint32_t mask) const noexcept
    {
        for (uint32_t i = 0U; i < kVtdPollLimit; ++i) {
            if ((Mmio::read32(m_mmioBase, offset) & mask) == mask) {
                return true;
            }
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
            if ((Mmio::read64(m_mmioBase, offset) & mask) == 0ULL) {
                return true;
            }
        }
        return false;
    }

    /// @brief Mapped virtual base address of the VT-d `MMIO` aperture.
    uintptr_t m_mmioBase { 0U };
    /// @brief Selected `AGAW` code (`kVtdAw39Bit` or `kVtdAw48Bit`).
    uint8_t m_awCode { 0U };
    /// @brief Compact bitmask of supported `SAGAW` widths.
    uint8_t m_sagawMask { 0U };
    /// @brief Decoded `CAP.ND` domain ceiling (`16..65536`).
    uint32_t m_maxDomains { 0U };
    /// @brief Byte offset of the `IOTLB` register block inside the `16 kB` aperture.
    uint32_t m_iotlbOffset { 0U };
    /// @brief True when `ECAP.C` indicates coherent page-table walks.
    bool m_coherent { false };
    /// @brief True when `ECAP.IR` indicates interrupt remapping support.
    bool m_supportsIr { false };
};

} // namespace victorios::hal
