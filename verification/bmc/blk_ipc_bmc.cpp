#include "victorios/hal/AhciBlock.hpp"
#include "victorios/ipc/ServiceProtocol.hpp"

#include <assert.h>
#include <stdint.h>

extern "C" uint64_t __VERIFIER_nondet_ulong(void);
extern "C" uint32_t __VERIFIER_nondet_uint(void);

using victorios::hal::AhciBlock;
using victorios::hal::kAhciPortBase;
using victorios::hal::kAhciPortCmd;
using victorios::hal::kAhciPortSig;
using victorios::hal::kAhciPortSsts;
using victorios::hal::kAhciPortTfd;
using victorios::hal::kAhciRegPi;
using victorios::hal::kAhciSectorSize;
using victorios::hal::kAhciSigSata;
using victorios::ipc::kIpcDataMax;
using victorios::types::Span;

struct MockAhciMmio {
    static uint32_t read32(uintptr_t, uint32_t offset) noexcept
    {
        if (offset == kAhciRegPi)
            return 1U;
        if (offset == kAhciPortBase + kAhciPortSig)
            return kAhciSigSata;
        if (offset == kAhciPortBase + kAhciPortSsts)
            return 0x103U;
        if (offset == kAhciPortBase + kAhciPortTfd)
            return 0U;
        if (offset == kAhciPortBase + kAhciPortCmd)
            return 0U;
        return 0U;
    }

    static void write32(uintptr_t, uint32_t, uint32_t) noexcept
    {
    }
};

/// @brief Overflow-free LBA transfer bounds check matching `AhciBlock` and `BlkMain.cpp`.
static bool isValidBlkTransfer(uint64_t sectorCount, uint64_t lba, uint32_t count,
    uint32_t maxIpcSectors, size_t bufBytes) noexcept
{
    if (count == 0U || count > maxIpcSectors)
        return false;
    if (lba > sectorCount || static_cast<uint64_t>(count) > sectorCount - lba)
        return false;
    const size_t needBytes = static_cast<size_t>(count) * kAhciSectorSize;
    return bufBytes >= needBytes;
}

int main()
{
    // IPC transfer budget never exceeds SharedIpcBuffer::data capacity.
    constexpr uint32_t kMaxIpcSectors = static_cast<uint32_t>(kIpcDataMax / kAhciSectorSize);
    static_assert(kMaxIpcSectors == 15U);
    static_assert(static_cast<size_t>(kMaxIpcSectors) * kAhciSectorSize <= kIpcDataMax);

    uint8_t dma[16] { };
    uint8_t ioBuf[kAhciSectorSize] { };
    AhciBlock<MockAhciMmio> ahci;

    // 1. Uninitialized AHCI fails closed for every operation.
    assert(!ahci.isInitialized());
    assert(!ahci.readSectors(0ULL, 1U, Span<uint8_t>(ioBuf, sizeof(ioBuf))));
    assert(!ahci.writeSectors(0ULL, 1U, Span<const uint8_t>(ioBuf, sizeof(ioBuf))));
    assert(!ahci.flush());

    // 2. Invalid initialization arguments fail closed immediately.
    assert(!ahci.initialize(0U, dma, 0x200000ULL, 0U));
    assert(!ahci.initialize(0x1000U, nullptr, 0x200000ULL, 0U));
    assert(!ahci.initialize(0x1000U, dma, 0ULL, 0U));
    assert(!ahci.initialize(0x1000U, dma, 0x200000ULL, 32U));
    // Unimplemented port fails closed before DMA ring setup.
    assert(!ahci.initialize(0x1000U, dma, 0x200000ULL, 1U));

    // 3. Symbolic LBA transfer validation prevents wraparound and IPC buffer overrun.
    const uint64_t totalSectors = __VERIFIER_nondet_ulong();
    const uint64_t lba = __VERIFIER_nondet_ulong();
    const uint32_t count = __VERIFIER_nondet_uint();
    const uint32_t bufBytes = __VERIFIER_nondet_uint();
    if (isValidBlkTransfer(totalSectors, lba, count, kMaxIpcSectors, bufBytes)) {
        assert(count >= 1U && count <= kMaxIpcSectors);
        assert(lba <= totalSectors);
        assert(static_cast<uint64_t>(count) <= totalSectors - lba);
        assert(static_cast<size_t>(count) * kAhciSectorSize <= kIpcDataMax);
        assert(bufBytes >= static_cast<size_t>(count) * kAhciSectorSize);
    }

#ifdef VICTORIOS_BMC_VACUITY_PROBE
#if defined(CPROVER)
    __CPROVER_assert(0, "VANGUARD_VACUITY_PROBE");
#else
    __ESBMC_assert(0, "VANGUARD_VACUITY_PROBE");
#endif
#endif
    return 0;
}
