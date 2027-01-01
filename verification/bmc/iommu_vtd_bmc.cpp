// @esbmc-no-irep2-adjust
#include "victorios/hal/IommuVtd.hpp"
#include "victorios/hal/IommuVtdHw.hpp"

#include <stddef.h>
#include <stdint.h>

extern "C" {
/// @brief Symbolic unsigned 8-bit integer supplied by the model checker.
/// @return Nondeterministic 8-bit value.
uint8_t __VERIFIER_nondet_uchar(void);
/// @brief Symbolic unsigned 16-bit integer supplied by the model checker.
/// @return Nondeterministic 16-bit value.
uint16_t __VERIFIER_nondet_ushort(void);
/// @brief Symbolic unsigned 64-bit integer supplied by the model checker.
/// @return Nondeterministic 64-bit value.
uint64_t __VERIFIER_nondet_ulong(void);
}

#if defined(__ESBMC__)
extern "C" void __VERIFIER_assert(int condition);
/// @brief Assert that condition holds on every feasible execution path.
#define VICTORIOS_VERIFY_ASSERT(condition) __VERIFIER_assert(condition)
#elif defined(CPROVER)
/// @brief Assert that condition holds on every feasible execution path.
#define VICTORIOS_VERIFY_ASSERT(condition) __CPROVER_assert((condition), #condition)
#else
#include <assert.h>
/// @brief Assert that condition holds on every feasible execution path.
#define VICTORIOS_VERIFY_ASSERT(condition) assert(condition)
#endif

/// @brief Compute an ACPI modulo-256 checksum byte.
/// @param data Pointer to table bytes.
/// @param len Total byte count.
/// @return Checksum byte making the table sum to zero modulo 256.
static uint8_t computeChecksum(const uint8_t* data, size_t len) noexcept
{
    uint8_t sum = 0U;
    for (size_t i = 0U; i < len; ++i)
        sum = static_cast<uint8_t>(sum + data[i]);
    return static_cast<uint8_t>(0U - sum);
}

/// @brief Bounded synthetic ACPI memory backend for DMAR parser verification.
struct MockDmarMemory {
    /// @brief Synthetic RSDP physical address.
    static constexpr uint64_t kRsdpPhys = 0x1000ULL;
    /// @brief Synthetic RSDT physical address.
    static constexpr uint64_t kRsdtPhys = 0x2000ULL;
    /// @brief Synthetic DMAR physical address.
    static constexpr uint64_t kDmarPhys = 0x3000ULL;

    /// @brief Backing buffer for RSDP.
    static inline uint8_t rsdpBuf[sizeof(victorios::hal::AcpiRsdp)] {};
    /// @brief Backing buffer for RSDT with one entry.
    static inline uint8_t rsdtBuf[sizeof(victorios::hal::AcpiSdtHeader) + 4U] {};
    /// @brief Backing buffer for DMAR header and one DRHD entry.
    static inline uint8_t dmarBuf[sizeof(victorios::hal::AcpiDmarHeader) + 16U] {};

    /// @brief Return pointer for synthetic physical ACPI addresses.
    /// @param phys Synthetic physical address.
    /// @return Buffer pointer, or nullptr when unknown.
    static const void* readPtr(uint64_t phys) noexcept
    {
        if (phys == kRsdpPhys)
            return rsdpBuf;
        if (phys == kRsdtPhys)
            return rsdtBuf;
        if (phys == kDmarPhys)
            return dmarBuf;
        return nullptr;
    }
};

/// @brief Bounded static frame allocator mock for VT-d SLPT verification.
struct MockVtdFrameBackend {
    /// @brief Maximum allocated 4 KiB frames in the bounded model.
    static constexpr size_t kMaxFrames = 8U;

    /// @brief Typed root-table buffer matching `VtdRootEntry` to avoid cast blowup in Z3.
    alignas(4096) static inline victorios::hal::VtdRootEntry tRoot[victorios::hal::kVtdRootEntries] {};
    /// @brief Synthetic VT-d table frame 1 (`nicSlpt`).
    alignas(4096) static inline uint64_t t1[512] {};
    /// @brief Synthetic VT-d table frame 2 (`blkSlpt`).
    alignas(4096) static inline uint64_t t2[512] {};
    /// @brief Synthetic VT-d table frame 3.
    alignas(4096) static inline uint64_t t3[512] {};
    /// @brief Synthetic VT-d table frame 4.
    alignas(4096) static inline uint64_t t4[512] {};
    /// @brief Synthetic VT-d table frame 5.
    alignas(4096) static inline uint64_t t5[512] {};
    /// @brief Synthetic VT-d table frame 6.
    alignas(4096) static inline uint64_t t6[512] {};
    /// @brief Typed context-table buffer matching `VtdContextEntry` to avoid cast blowup in Z3.
    alignas(4096) static inline victorios::hal::VtdContextEntry tCtx[victorios::hal::kVtdRootEntries] {};
    /// @brief Next unallocated frame index (slot 0 stays reserved).
    size_t nextFrame { 0U };

    /// @brief Allocate one zeroed synthetic 4 KiB frame.
    /// @return Page-aligned synthetic physical address, or zero on exhaustion.
    uint64_t allocateZeroedFrame() noexcept
    {
        if (nextFrame >= kMaxFrames)
            return 0ULL;
        const size_t idx = nextFrame++;
        return static_cast<uint64_t>(idx + 1U) * victorios::mm::kPageSize4K;
    }

    /// @brief Release a synthetic frame (no-op in monotonic BMC pool).
    /// @param phys Frame address.
    /// @return True when address belongs to the pool.
    bool freeFrame(uint64_t phys) noexcept
    {
        const size_t idx = static_cast<size_t>(phys / victorios::mm::kPageSize4K);
        return idx >= 1U && idx <= kMaxFrames;
    }

    /// @brief Translate synthetic physical address into backing buffer pointer.
    /// @param phys Page-aligned synthetic physical address.
    /// @return Pointer to backing frame, or nullptr when invalid.
    void* physToVirt(uint64_t phys) noexcept
    {
        const size_t idx = static_cast<size_t>(phys / victorios::mm::kPageSize4K);
        switch (idx) {
        case 1U:
            return tRoot;
        case 2U:
            return t1;
        case 3U:
            return t2;
        case 4U:
            return t3;
        case 5U:
            return t4;
        case 6U:
            return t5;
        case 7U:
            return t6;
        case 8U:
            return tCtx;
        default:
            return nullptr;
        }
    }
};

/// @brief Mock 64-bit MMIO backend modeling Intel VT-d registers.
struct MockVtdMmio {
    /// @brief Synthetic CAP register value supporting 39-bit and 48-bit SAGAW.
    static inline uint64_t cap { victorios::hal::kVtdCapSagaw39 | victorios::hal::kVtdCapSagaw48 };
    /// @brief Synthetic ECAP register value placing IOTLB registers at offset 0x100.
    static inline uint64_t ecap { (0x10ULL << 8U) };
    /// @brief Synthetic GSTS status register word.
    static inline uint32_t gsts { 0U };
    /// @brief Synthetic RTADDR register value.
    static inline uint64_t rtaddr { 0ULL };
    /// @brief Synthetic IRTA register value.
    static inline uint64_t irta { 0ULL };
    /// @brief Synthetic CCMD register value.
    static inline uint64_t ccmd { 0ULL };
    /// @brief Synthetic IOTLB invalidate register value.
    static inline uint64_t iotlb { 0ULL };
    /// @brief Synthetic FSTS fault status word.
    static inline uint32_t fsts { 0U };

    /// @brief Read a 32-bit VT-d register.
    /// @param base Unused synthetic MMIO base.
    /// @param offset Register byte offset.
    /// @return Register value.
    static uint32_t read32(uintptr_t base, uint32_t offset) noexcept
    {
        (void)base;
        if (offset == victorios::hal::kVtdRegGsts)
            return gsts;
        if (offset == victorios::hal::kVtdRegFsts)
            return fsts;
        return 0U;
    }

    /// @brief Write a 32-bit VT-d register.
    /// @param base Unused synthetic MMIO base.
    /// @param offset Register byte offset.
    /// @param value Value to write.
    static void write32(uintptr_t base, uint32_t offset, uint32_t value) noexcept
    {
        (void)base;
        if (offset == victorios::hal::kVtdRegGcmd) {
            if ((value & victorios::hal::kVtdGcmdSrtp) != 0U)
                gsts |= victorios::hal::kVtdGcmdSrtp;
            if ((value & victorios::hal::kVtdGcmdSirtp) != 0U)
                gsts |= victorios::hal::kVtdGcmdSirtp;
            if ((value & victorios::hal::kVtdGcmdIre) != 0U)
                gsts |= victorios::hal::kVtdGcmdIre;
            if ((value & victorios::hal::kVtdGcmdTe) != 0U)
                gsts |= victorios::hal::kVtdGcmdTe;
        }
    }

    /// @brief Read a 64-bit VT-d register.
    /// @param base Unused synthetic MMIO base.
    /// @param offset Register byte offset.
    /// @return Register value.
    static uint64_t read64(uintptr_t base, uint32_t offset) noexcept
    {
        (void)base;
        if (offset == victorios::hal::kVtdRegCap)
            return cap;
        if (offset == victorios::hal::kVtdRegEcap)
            return ecap;
        if (offset == victorios::hal::kVtdRegRtaddr)
            return rtaddr;
        if (offset == victorios::hal::kVtdRegIrta)
            return irta;
        if (offset == victorios::hal::kVtdRegCcmd)
            return ccmd;
        if (offset == 0x108U)
            return iotlb;
        return 0ULL;
    }

    /// @brief Write a 64-bit VT-d register.
    /// @param base Unused synthetic MMIO base.
    /// @param offset Register byte offset.
    /// @param value Value to write.
    static void write64(uintptr_t base, uint32_t offset, uint64_t value) noexcept
    {
        (void)base;
        if (offset == victorios::hal::kVtdRegRtaddr)
            rtaddr = value;
        else if (offset == victorios::hal::kVtdRegIrta)
            irta = value;
        else if (offset == victorios::hal::kVtdRegCcmd)
            ccmd = value & ~victorios::hal::kVtdCcmdIcc;
        else if (offset == 0x108U)
            iotlb = value & ~victorios::hal::kVtdIotlbIvt;
    }
};

/// @brief Bounded model checking entry point for IommuVtd.hpp.
/// @return Zero when every assertion holds.
int main()
{
    using namespace victorios::hal;

    // Build minimal valid RSDP -> RSDT -> DMAR chain.
    auto* dmar             = reinterpret_cast<AcpiDmarHeader*>(MockDmarMemory::dmarBuf);
    dmar->sdt.signature[0] = 'D';
    dmar->sdt.signature[1] = 'M';
    dmar->sdt.signature[2] = 'A';
    dmar->sdt.signature[3] = 'R';
    dmar->sdt.length       = static_cast<uint32_t>(sizeof(MockDmarMemory::dmarBuf));
    dmar->sdt.checksum     = 0U;
    const uint8_t symHaw   = __VERIFIER_nondet_uchar();
    dmar->hostAddressWidth = symHaw;
    uint8_t* drhd          = MockDmarMemory::dmarBuf + sizeof(AcpiDmarHeader);
    drhd[0]                = 0U;
    drhd[1]                = 0U;
    drhd[2]                = 16U;
    drhd[3]                = 0U;
    drhd[4]                = kDmarDrhdIncludePciAll;
    drhd[8]                = 0x00U;
    drhd[9]                = 0x00U;
    drhd[10]               = 0xD9U;
    drhd[11]               = 0xFEU; // 0xFED90000
    dmar->sdt.checksum     = computeChecksum(MockDmarMemory::dmarBuf, sizeof(MockDmarMemory::dmarBuf));

    auto* rsdt         = reinterpret_cast<AcpiSdtHeader*>(MockDmarMemory::rsdtBuf);
    rsdt->signature[0] = 'R';
    rsdt->signature[1] = 'S';
    rsdt->signature[2] = 'D';
    rsdt->signature[3] = 'T';
    rsdt->length       = static_cast<uint32_t>(sizeof(MockDmarMemory::rsdtBuf));
    rsdt->checksum     = 0U;
    uint8_t* rsdtEntry = MockDmarMemory::rsdtBuf + sizeof(AcpiSdtHeader);
    rsdtEntry[0]       = static_cast<uint8_t>(MockDmarMemory::kDmarPhys & 0xFFU);
    rsdtEntry[1]       = static_cast<uint8_t>((MockDmarMemory::kDmarPhys >> 8U) & 0xFFU);
    rsdtEntry[2]       = static_cast<uint8_t>((MockDmarMemory::kDmarPhys >> 16U) & 0xFFU);
    rsdtEntry[3]       = static_cast<uint8_t>((MockDmarMemory::kDmarPhys >> 24U) & 0xFFU);
    rsdt->checksum     = computeChecksum(MockDmarMemory::rsdtBuf, sizeof(MockDmarMemory::rsdtBuf));

    auto* rsdp         = reinterpret_cast<AcpiRsdp*>(MockDmarMemory::rsdpBuf);
    rsdp->signature[0] = 'R';
    rsdp->signature[1] = 'S';
    rsdp->signature[2] = 'D';
    rsdp->signature[3] = ' ';
    rsdp->signature[4] = 'P';
    rsdp->signature[5] = 'T';
    rsdp->signature[6] = 'R';
    rsdp->signature[7] = ' ';
    rsdp->revision     = 0U;
    rsdp->rsdtAddress  = static_cast<uint32_t>(MockDmarMemory::kRsdtPhys);
    rsdp->checksum     = 0U;
    rsdp->checksum     = computeChecksum(MockDmarMemory::rsdpBuf, kAcpiRsdpV1Len);

    DmarInfo dmarInfo {};
    VICTORIOS_VERIFY_ASSERT(AcpiDmarParser<MockDmarMemory>::parse(MockDmarMemory::kRsdpPhys, dmarInfo));
    VICTORIOS_VERIFY_ASSERT(dmarInfo.hostAddressWidth == symHaw);
    VICTORIOS_VERIFY_ASSERT(dmarInfo.unitCount == 1U);
    VICTORIOS_VERIFY_ASSERT(dmarInfo.units[0].registerBase == 0xFED90000ULL);

    // Corrupt DMAR checksum: parser must fail closed.
    MockDmarMemory::dmarBuf[sizeof(MockDmarMemory::dmarBuf) - 1U] ^= 0xFFU;
    VICTORIOS_VERIFY_ASSERT(!AcpiDmarParser<MockDmarMemory>::parse(MockDmarMemory::kRsdpPhys, dmarInfo));

    // Concrete domain ID and BDF bounds keep Z3 fast; DMAR HAW and CAP stay symbolic.
    const uint16_t domId = 1U;
    const uint8_t badDev = 32U;
    const uint8_t badFn  = 8U;

    MockVtdFrameBackend backend;
    VtdDomainTable<MockVtdFrameBackend> table(backend);
    VICTORIOS_VERIFY_ASSERT(table.initialize(kVtdAw39Bit));

    uint64_t nicSlpt = 0ULL;
    uint64_t blkSlpt = 0ULL;
    VICTORIOS_VERIFY_ASSERT(!table.createDomain(0U, nicSlpt));
    VICTORIOS_VERIFY_ASSERT(table.createDomain(domId, nicSlpt));
    VICTORIOS_VERIFY_ASSERT(table.createDomain(2U, blkSlpt));

    constexpr uint64_t kNicDma     = 0x200000ULL;
    constexpr uint64_t kBlkDma     = 0x210000ULL;
    constexpr uint64_t kKernelPhys = 0x100000ULL;
    VICTORIOS_VERIFY_ASSERT(table.mapDmaRange(nicSlpt, kNicDma, kNicDma, 1U, true));
    VICTORIOS_VERIFY_ASSERT(table.mapDmaRange(blkSlpt, kBlkDma, kBlkDma, 1U, true));
    VICTORIOS_VERIFY_ASSERT(!table.attachDevice(0U, 3U, 0U, 0U, nicSlpt));
    VICTORIOS_VERIFY_ASSERT(!table.attachDevice(0U, badDev, 0U, domId, nicSlpt));
    VICTORIOS_VERIFY_ASSERT(!table.attachDevice(0U, 3U, badFn, domId, nicSlpt));
    VICTORIOS_VERIFY_ASSERT(table.attachDevice(0U, 3U, 0U, domId, nicSlpt));
    VICTORIOS_VERIFY_ASSERT(table.attachDevice(0U, 31U, 2U, 2U, blkSlpt));

    uint16_t boundDom  = 0U;
    uint64_t boundRoot = 0ULL;
    VICTORIOS_VERIFY_ASSERT(table.isDeviceAttached(0U, 3U, 0U, boundDom, boundRoot));
    VICTORIOS_VERIFY_ASSERT(boundDom == domId);
    VICTORIOS_VERIFY_ASSERT(boundRoot == nicSlpt);
    VICTORIOS_VERIFY_ASSERT(table.isDeviceAttached(0U, 31U, 2U, boundDom, boundRoot));
    VICTORIOS_VERIFY_ASSERT(boundDom == 2U);
    VICTORIOS_VERIFY_ASSERT(boundRoot == blkSlpt);

    uint64_t outPhys  = 0ULL;
    uint64_t outFlags = 0ULL;
    VICTORIOS_VERIFY_ASSERT(table.translateDma(nicSlpt, kNicDma, outPhys, outFlags));
    VICTORIOS_VERIFY_ASSERT(outPhys == kNicDma);
    VICTORIOS_VERIFY_ASSERT((outFlags & (kVtdSlRead | kVtdSlWrite)) == (kVtdSlRead | kVtdSlWrite));
    // Cross-domain and kernel physical addresses remain unmapped for domain 1.
    VICTORIOS_VERIFY_ASSERT(!table.translateDma(nicSlpt, kBlkDma, outPhys, outFlags));
    VICTORIOS_VERIFY_ASSERT(!table.translateDma(nicSlpt, kKernelPhys, outPhys, outFlags));

    // Hardware controller rejects symbolic unsupported SAGAW and enables translation when valid.
    IommuVtd<MockVtdMmio> iommu;
    const uint64_t badCap = __VERIFIER_nondet_ulong() & ~(kVtdCapSagaw39 | kVtdCapSagaw48);
    MockVtdMmio::cap      = badCap;
    VICTORIOS_VERIFY_ASSERT(!iommu.probe(0x1000U));
    MockVtdMmio::cap = kVtdCapSagaw39 | kVtdCapSagaw48;
    VICTORIOS_VERIFY_ASSERT(iommu.probe(0x1000U));
    VICTORIOS_VERIFY_ASSERT(iommu.addressWidthCode() == kVtdAw48Bit);
    VICTORIOS_VERIFY_ASSERT(iommu.setRootTable(table.rootTablePhys()));
    VICTORIOS_VERIFY_ASSERT(iommu.invalidateGlobal());
    VICTORIOS_VERIFY_ASSERT(iommu.enableInterruptRemapping(0x9000ULL, 7U));
    VICTORIOS_VERIFY_ASSERT(iommu.enableTranslation());
    VICTORIOS_VERIFY_ASSERT(MockVtdMmio::rtaddr == table.rootTablePhys());
    VICTORIOS_VERIFY_ASSERT((MockVtdMmio::gsts & kVtdGcmdTe) != 0U);
    VICTORIOS_VERIFY_ASSERT(!iommu.hasPendingFault());
    VtdCommonCaps common {};
    VICTORIOS_VERIFY_ASSERT(IommuVtd<MockVtdMmio>::intersectCapabilities(&iommu, 1U, common));
    VICTORIOS_VERIFY_ASSERT(common.awCode == kVtdAw48Bit);
    VICTORIOS_VERIFY_ASSERT(table.detachDevice(0U, 3U, 0U));
    VICTORIOS_VERIFY_ASSERT(table.unmapDmaRange(nicSlpt, kNicDma, 1U));
    VICTORIOS_VERIFY_ASSERT(!table.translateDma(nicSlpt, kNicDma, outPhys, outFlags));

#ifdef VICTORIOS_BMC_VACUITY_PROBE
#if defined(CPROVER)
    __CPROVER_assert(0, "VANGUARD_VACUITY_PROBE");
#else
    __ESBMC_assert(0, "VANGUARD_VACUITY_PROBE");
#endif
#endif

    return 0;
}
