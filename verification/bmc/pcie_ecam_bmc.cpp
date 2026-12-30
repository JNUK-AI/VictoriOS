// @esbmc-no-irep2-adjust
#include "victorios/hal/PcieEcam.hpp"

#include <stddef.h>
#include <stdint.h>

extern "C" {
/// @brief Symbolic unsigned 8-bit integer supplied by the model checker.
/// @return Nondeterministic 8-bit value.
uint8_t __VERIFIER_nondet_uchar(void);
/// @brief Symbolic unsigned 16-bit integer supplied by the model checker.
/// @return Nondeterministic 16-bit value.
uint16_t __VERIFIER_nondet_ushort(void);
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
/// @param len Byte length.
/// @return Checksum byte making the table sum to zero modulo 256.
static uint8_t computeChecksum(const uint8_t* data, size_t len) noexcept
{
    uint8_t sum = 0U;
    for (size_t i = 0U; i < len; ++i)
        sum = static_cast<uint8_t>(sum + data[i]);
    return static_cast<uint8_t>(0U - sum);
}

/// @brief Synthetic ACPI memory backing for `AcpiMcfgParser` verification.
struct MockMcfgMemory {
    /// @brief Synthetic RSDP physical address.
    static constexpr uint64_t kRsdpPhys = 0x1000ULL;
    /// @brief Synthetic RSDT physical address.
    static constexpr uint64_t kRsdtPhys = 0x2000ULL;
    /// @brief Synthetic MCFG physical address.
    static constexpr uint64_t kMcfgPhys = 0x3000ULL;

    /// @brief Backing buffer for RSDP.
    static inline uint8_t rsdpBuf[sizeof(victorios::hal::AcpiRsdp)] {};
    /// @brief Backing buffer for RSDT with one entry.
    static inline uint8_t rsdtBuf[sizeof(victorios::hal::AcpiSdtHeader) + 4U] {};
    /// @brief Backing buffer for MCFG header and one segment entry.
    static inline uint8_t mcfgBuf[sizeof(victorios::hal::AcpiMcfgHeader) + sizeof(victorios::hal::AcpiMcfgEntry)] {};

    /// @brief Resolve synthetic physical ACPI address to buffer pointer.
    /// @param phys Synthetic physical address.
    /// @return Buffer pointer, or nullptr when unknown.
    static const void* readPtr(uint64_t phys) noexcept
    {
        if (phys == kRsdpPhys)
            return rsdpBuf;
        if (phys == kRsdtPhys)
            return rsdtBuf;
        if (phys == kMcfgPhys)
            return mcfgBuf;
        return nullptr;
    }
};

/// @brief Mock 32-bit MMIO device modelling ECAM capability chains and MSI-X tables.
struct MockEcamMmio {
    /// @brief Backing storage for status/cap pointer and cyclic capability nodes.
    static inline uint32_t regs[64] {};
    /// @brief Recorded writes to the MSI-X table entry.
    static inline uint32_t msixEntry[4] {};

    /// @brief Read one 32-bit ECAM word.
    /// @param base Unused synthetic base.
    /// @param offset Byte offset within the 4 KiB function window.
    /// @return Stored register word.
    static uint32_t read32(uintptr_t base, uint32_t offset) noexcept
    {
        (void)base;
        if ((offset & 0xFFFU) >= 0x100U)
            return 0U;
        const uint32_t idx = (offset & 0xFFU) >> 2U;
        return (idx < 64U) ? regs[idx] : 0U;
    }

    /// @brief Write one 32-bit word into mock MSI-X table storage.
    /// @param base Unused synthetic base.
    /// @param offset Byte offset within the table.
    /// @param value Word to store.
    static void write32(uintptr_t base, uint32_t offset, uint32_t value) noexcept
    {
        (void)base;
        const uint32_t idx = offset >> 2U;
        if (idx < 4U)
            msixEntry[idx] = value;
    }
};

/// @brief Mock 32-bit legacy PCI I/O transport returning absent device vendor IDs.
struct MockAbsentPciIo {
    /// @brief Return all-ones vendor dword for every read.
    /// @param port Unused PCI I/O port.
    /// @return `0xFFFFFFFF`.
    static uint32_t readDword(uint16_t port) noexcept
    {
        (void)port;
        return 0xFFFFFFFFU;
    }

    /// @brief Discard config writes for absent devices.
    /// @param port Unused PCI I/O port.
    /// @param value Unused write payload.
    static void writeDword(uint16_t port, uint32_t value) noexcept
    {
        (void)port;
        (void)value;
    }
};

/// @brief Bounded model checking entry point for `PcieEcam.hpp`.
/// @return Zero when every assertion holds.
int main()
{
    using namespace victorios::hal;

    auto* mcfg             = reinterpret_cast<AcpiMcfgHeader*>(MockMcfgMemory::mcfgBuf);
    mcfg->sdt.signature[0] = 'M';
    mcfg->sdt.signature[1] = 'C';
    mcfg->sdt.signature[2] = 'F';
    mcfg->sdt.signature[3] = 'G';
    mcfg->sdt.length       = static_cast<uint32_t>(sizeof(MockMcfgMemory::mcfgBuf));
    mcfg->sdt.checksum     = 0U;
    uint8_t* entry         = MockMcfgMemory::mcfgBuf + sizeof(AcpiMcfgHeader);
    entry[2]               = 0x00U;
    entry[3]               = 0xE0U; // 0xE0000000
    entry[10]              = 0U;
    entry[11]              = 7U;
    mcfg->sdt.checksum     = computeChecksum(MockMcfgMemory::mcfgBuf, sizeof(MockMcfgMemory::mcfgBuf));

    auto* rsdt         = reinterpret_cast<AcpiSdtHeader*>(MockMcfgMemory::rsdtBuf);
    rsdt->signature[0] = 'R';
    rsdt->signature[1] = 'S';
    rsdt->signature[2] = 'D';
    rsdt->signature[3] = 'T';
    rsdt->length       = static_cast<uint32_t>(sizeof(MockMcfgMemory::rsdtBuf));
    rsdt->checksum     = 0U;
    uint8_t* rptr      = MockMcfgMemory::rsdtBuf + sizeof(AcpiSdtHeader);
    rptr[0]            = static_cast<uint8_t>(MockMcfgMemory::kMcfgPhys & 0xFFU);
    rptr[1]            = static_cast<uint8_t>((MockMcfgMemory::kMcfgPhys >> 8U) & 0xFFU);
    rptr[2]            = static_cast<uint8_t>((MockMcfgMemory::kMcfgPhys >> 16U) & 0xFFU);
    rptr[3]            = static_cast<uint8_t>((MockMcfgMemory::kMcfgPhys >> 24U) & 0xFFU);
    rsdt->checksum     = computeChecksum(MockMcfgMemory::rsdtBuf, sizeof(MockMcfgMemory::rsdtBuf));

    auto* rsdp         = reinterpret_cast<AcpiRsdp*>(MockMcfgMemory::rsdpBuf);
    rsdp->signature[0] = 'R';
    rsdp->signature[1] = 'S';
    rsdp->signature[2] = 'D';
    rsdp->signature[3] = ' ';
    rsdp->signature[4] = 'P';
    rsdp->signature[5] = 'T';
    rsdp->signature[6] = 'R';
    rsdp->signature[7] = ' ';
    rsdp->revision     = 0U;
    rsdp->rsdtAddress  = static_cast<uint32_t>(MockMcfgMemory::kRsdtPhys);
    rsdp->checksum     = 0U;
    rsdp->checksum     = computeChecksum(MockMcfgMemory::rsdpBuf, kAcpiRsdpV1Len);

    McfgInfo info {};
    VICTORIOS_VERIFY_ASSERT(AcpiMcfgParser<MockMcfgMemory>::parse(MockMcfgMemory::kRsdpPhys, info));
    VICTORIOS_VERIFY_ASSERT(info.segmentCount == 1U);
    VICTORIOS_VERIFY_ASSERT(info.segments[0].baseAddress == 0xE0000000ULL);
    VICTORIOS_VERIFY_ASSERT(info.segments[0].endBus == 7U);

    // Reject malformed checksum.
    MockMcfgMemory::mcfgBuf[sizeof(MockMcfgMemory::mcfgBuf) - 1U] ^= 0xFFU;
    VICTORIOS_VERIFY_ASSERT(!AcpiMcfgParser<MockMcfgMemory>::parse(MockMcfgMemory::kRsdpPhys, info));

    // Verify ECAM offset bounds for symbolic register offset.
    McfgSegment seg { 0xE0000000ULL, 0U, 0U, 7U };
    const uint16_t symReg = __VERIFIER_nondet_ushort();
    uint64_t outOff       = 0ULL;
    const bool ok         = PcieEcamSpace<MockEcamMmio>::computeOffset(seg, PciBdf { 0U, 5U, 0U, 0U }, symReg, outOff);
    VICTORIOS_VERIFY_ASSERT(ok == ((symReg <= 4092U) && ((symReg & 3U) == 0U)));

    // Cyclic capability chain must terminate cleanly with false.
    MockEcamMmio::regs[0x04U >> 2U] = static_cast<uint32_t>(kPcieStatusCapList) << 16U;
    MockEcamMmio::regs[0x34U >> 2U] = 0x40U;
    MockEcamMmio::regs[0x40U >> 2U] = 0x00004801U;
    MockEcamMmio::regs[0x48U >> 2U] = 0x00004010U;
    uint8_t foundCap                = 0U;
    VICTORIOS_VERIFY_ASSERT(!PcieEcamSpace<MockEcamMmio>::findCapability(
        seg, 0x1000U, PciBdf { 0U, 0U, 0U, 0U }, kPcieCapIdMsix, foundCap));

    // MSI-X programming keeps vector masked and preserves LAPIC prefix.
    const uint8_t symVec = __VERIFIER_nondet_uchar();
    MsiMessage msg {};
    const bool msiOk = PcieMsiEncoder::encodeLapicMsi(2U, symVec, false, false, msg);
    VICTORIOS_VERIFY_ASSERT(msiOk == ((symVec >= 32U) && (symVec <= 254U)));
    if (msiOk) {
        VICTORIOS_VERIFY_ASSERT((msg.address & 0xFFF00000ULL) == kLapicMsiBaseAddr);
        VICTORIOS_VERIFY_ASSERT(PcieMsiEncoder::programMsixEntryMasked<MockEcamMmio>(0x2000U, 0U, 4U, msg));
        VICTORIOS_VERIFY_ASSERT((MockEcamMmio::msixEntry[3] & kMsixVectorCtrlMask) != 0U);
    }

    // Extended capability walk rejects zero/0xFFFFFFFF headers and AER rejects invalid offsets.
    uint16_t extOff = 0U;
    VICTORIOS_VERIFY_ASSERT(!PcieEcamSpace<MockEcamMmio>::findExtendedCapability(
        seg, 0x1000U, PciBdf { 0U, 0U, 0U, 0U }, kPcieExtCapIdAer, extOff));
    AerSnapshot aerSnap {};
    VICTORIOS_VERIFY_ASSERT(
        !PcieAerInspector::readSnapshot<MockEcamMmio>(seg, 0x1000U, PciBdf { 0U, 0U, 0U, 0U }, 0x0080U, aerSnap));
    VICTORIOS_VERIFY_ASSERT(
        !PcieAerInspector::clearErrors<MockEcamMmio>(seg, 0x1000U, PciBdf { 0U, 0U, 0U, 0U }, aerSnap));
    uint8_t msiOff = 0U;
    VICTORIOS_VERIFY_ASSERT(
        !PcieMsiEncoder::findPciCapability<MockAbsentPciIo>(PciBdf { 0U, 0U, 0x14U, 0U }, kPcieCapIdMsi, msiOff));
    VICTORIOS_VERIFY_ASSERT(!PcieMsiEncoder::programPciMsi<MockAbsentPciIo>(PciBdf { 0U, 0U, 0x14U, 0U }, msg));

#ifdef VICTORIOS_BMC_VACUITY_PROBE
#if defined(CPROVER)
    __CPROVER_assert(0, "VANGUARD_VACUITY_PROBE");
#else
    __ESBMC_assert(0, "VANGUARD_VACUITY_PROBE");
#endif
#endif

    return 0;
}
