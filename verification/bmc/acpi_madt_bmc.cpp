// @esbmc-no-irep2-adjust
#include "victorios/hal/AcpiMadt.hpp"

#include <stddef.h>
#include <stdint.h>

extern "C" {
/// @brief Symbolic unsigned 8-bit integer supplied by the model checker.
/// @return Nondeterministic 8-bit value.
uint8_t __VERIFIER_nondet_uchar(void);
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

/// @brief Compute an ACPI checksum byte so the table sums to zero modulo 256.
/// @param data Pointer to table bytes.
/// @param len Total table byte length.
/// @return Checksum byte to place into the table checksum field.
static uint8_t computeChecksum(const uint8_t* data, size_t len)
{
    uint8_t sum = 0U;
    for (size_t i = 0U; i < len; ++i)
        sum = static_cast<uint8_t>(sum + data[i]);
    return static_cast<uint8_t>(0U - sum);
}

/// @brief Fixed synthetic ACPI table buffer mapped through PhysReadBackend.
struct MockAcpiMemory {
    /// @brief RSDP physical address token.
    static constexpr uint64_t kRsdpPhys = 0x1000ULL;
    /// @brief RSDT physical address token.
    static constexpr uint64_t kRsdtPhys = 0x2000ULL;
    /// @brief MADT physical address token.
    static constexpr uint64_t kMadtPhys = 0x3000ULL;

    /// @brief Backing buffer for the RSDP table.
    static inline uint8_t rsdpBuf[sizeof(victorios::hal::AcpiRsdp)] { };
    /// @brief Backing buffer for the RSDT table.
    static inline uint8_t rsdtBuf[sizeof(victorios::hal::AcpiSdtHeader) + 4U] { };
    /// @brief Backing buffer for the MADT table (header + LAPIC + IOAPIC).
    static inline uint8_t madtBuf[sizeof(victorios::hal::AcpiMadtHeader) + 8U + 12U] { };

    /// @brief Map synthetic physical table addresses to static buffers.
    /// @param phys Synthetic physical address token.
    /// @return Pointer to matching table buffer, or nullptr when unknown.
    static const void* readPtr(uint64_t phys) noexcept
    {
        if (phys == kRsdpPhys)
            return rsdpBuf;
        if (phys == kRsdtPhys)
            return rsdtBuf;
        if (phys == kMadtPhys)
            return madtBuf;
        return nullptr;
    }
};

/// @brief Bounded model checking entry point for AcpiMadt.hpp.
/// @return Zero when every assertion holds.
int main()
{
    // Populate minimal valid MADT with 1 enabled Local APIC and 1 IOAPIC.
    auto* madt = reinterpret_cast<victorios::hal::AcpiMadtHeader*>(MockAcpiMemory::madtBuf);
    madt->sdt.signature[0] = 'A';
    madt->sdt.signature[1] = 'P';
    madt->sdt.signature[2] = 'I';
    madt->sdt.signature[3] = 'C';
    madt->sdt.length = static_cast<uint32_t>(sizeof(MockAcpiMemory::madtBuf));
    madt->sdt.checksum = 0U;
    madt->lapicAddress = 0xFEE00000U;

    const uint8_t apicId = __VERIFIER_nondet_uchar();
    uint8_t* lapicRec = MockAcpiMemory::madtBuf + sizeof(victorios::hal::AcpiMadtHeader);
    lapicRec[0] = victorios::hal::kMadtEntryLocalApic;
    lapicRec[1] = 8U;
    lapicRec[2] = 0U;
    lapicRec[3] = apicId;
    lapicRec[4] = 1U; // Enabled

    uint8_t* ioApicRec = lapicRec + 8U;
    ioApicRec[0] = victorios::hal::kMadtEntryIoApic;
    ioApicRec[1] = 12U;
    ioApicRec[2] = 1U;
    ioApicRec[3] = 0U;
    ioApicRec[4] = 0x00U;
    ioApicRec[5] = 0x00U;
    ioApicRec[6] = 0xC0U;
    ioApicRec[7] = 0xFEU; // 0xFEC00000

    madt->sdt.checksum = computeChecksum(MockAcpiMemory::madtBuf, sizeof(MockAcpiMemory::madtBuf));

    // Populate minimal valid RSDT pointing to MADT.
    auto* rsdt = reinterpret_cast<victorios::hal::AcpiSdtHeader*>(MockAcpiMemory::rsdtBuf);
    rsdt->signature[0] = 'R';
    rsdt->signature[1] = 'S';
    rsdt->signature[2] = 'D';
    rsdt->signature[3] = 'T';
    rsdt->length = static_cast<uint32_t>(sizeof(MockAcpiMemory::rsdtBuf));
    rsdt->checksum = 0U;
    uint8_t* rsdtEntry = MockAcpiMemory::rsdtBuf + sizeof(victorios::hal::AcpiSdtHeader);
    rsdtEntry[0] = static_cast<uint8_t>(MockAcpiMemory::kMadtPhys & 0xFFU);
    rsdtEntry[1] = static_cast<uint8_t>((MockAcpiMemory::kMadtPhys >> 8U) & 0xFFU);
    rsdtEntry[2] = static_cast<uint8_t>((MockAcpiMemory::kMadtPhys >> 16U) & 0xFFU);
    rsdtEntry[3] = static_cast<uint8_t>((MockAcpiMemory::kMadtPhys >> 24U) & 0xFFU);
    rsdt->checksum = computeChecksum(MockAcpiMemory::rsdtBuf, sizeof(MockAcpiMemory::rsdtBuf));

    // Populate minimal valid RSDP v1 pointing to RSDT.
    auto* rsdp = reinterpret_cast<victorios::hal::AcpiRsdp*>(MockAcpiMemory::rsdpBuf);
    rsdp->signature[0] = 'R';
    rsdp->signature[1] = 'S';
    rsdp->signature[2] = 'D';
    rsdp->signature[3] = ' ';
    rsdp->signature[4] = 'P';
    rsdp->signature[5] = 'T';
    rsdp->signature[6] = 'R';
    rsdp->signature[7] = ' ';
    rsdp->revision = 0U;
    rsdp->rsdtAddress = static_cast<uint32_t>(MockAcpiMemory::kRsdtPhys);
    rsdp->checksum = 0U;
    rsdp->checksum = computeChecksum(MockAcpiMemory::rsdpBuf, victorios::hal::kAcpiRsdpV1Len);

    victorios::hal::MadtInfo info;
    VICTORIOS_VERIFY_ASSERT(!victorios::hal::AcpiMadtParser<MockAcpiMemory>::parse(0ULL, info));
    VICTORIOS_VERIFY_ASSERT(
        victorios::hal::AcpiMadtParser<MockAcpiMemory>::parse(MockAcpiMemory::kRsdpPhys, info));
    VICTORIOS_VERIFY_ASSERT(info.lapicAddress == 0xFEE00000ULL);
    VICTORIOS_VERIFY_ASSERT(info.cpuCount == 1U);
    VICTORIOS_VERIFY_ASSERT(info.cpuCount <= victorios::hal::kMaxMadtCpus);
    VICTORIOS_VERIFY_ASSERT(info.cpuApicIds[0] == apicId);
    VICTORIOS_VERIFY_ASSERT(info.ioApicCount == 1U);
    VICTORIOS_VERIFY_ASSERT(info.ioApics[0].id == 1U);
    VICTORIOS_VERIFY_ASSERT(info.ioApics[0].mmioAddress == 0xFEC00000ULL);

    // Corrupted checksum must fail closed.
    MockAcpiMemory::madtBuf[sizeof(MockAcpiMemory::madtBuf) - 1U] ^= 0xFFU;
    VICTORIOS_VERIFY_ASSERT(
        !victorios::hal::AcpiMadtParser<MockAcpiMemory>::parse(MockAcpiMemory::kRsdpPhys, info));

#ifdef VICTORIOS_BMC_VACUITY_PROBE
#if defined(CPROVER)
    __CPROVER_assert(0, "VANGUARD_VACUITY_PROBE");
#else
    __ESBMC_assert(0, "VANGUARD_VACUITY_PROBE");
#endif
#endif

    return 0;
}
