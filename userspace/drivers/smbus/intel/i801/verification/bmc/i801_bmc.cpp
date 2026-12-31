// @esbmc-sources: userspace/drivers/smbus/intel/i801/src/I801Types.cpp
// @esbmc-extra-flags: --unwind 40
#include "smbus/intel/i801/I801Driver.hpp"

#include <assert.h>
#include <stddef.h>
#include <stdint.h>

extern "C" uint8_t __VERIFIER_nondet_uchar(void);
extern "C" uint16_t __VERIFIER_nondet_ushort(void);
extern "C" uint32_t __VERIFIER_nondet_uint(void);

namespace {

using smbus::intel::i801::SmbusBlockBuffer;
using smbus::intel::i801::SmbusStatus;

struct MockBmcIo {
    static inline uint8_t hstSts { 0U };
    static inline uint8_t auxSts { 0U };
    static inline uint8_t auxCtl { 0U };
    static inline uint8_t hstD0 { 0U };
    static inline uint8_t hstD1 { 0U };
    static inline bool stickBusy { false };
    static inline bool inUse { false };
    static inline uint32_t delayedPolls { 0U };

    static void reset() noexcept
    {
        hstSts       = 0U;
        auxSts       = 0U;
        auxCtl       = 0U;
        hstD0        = 0U;
        hstD1        = 0U;
        stickBusy    = false;
        inUse        = false;
        delayedPolls = 0U;
    }

    static uint8_t readByte(uint16_t port) noexcept
    {
        const uint16_t off = static_cast<uint16_t>(port & 0x1FU);
        if (off == smbus::intel::i801::kRegHstSts) {
            uint8_t val = stickBusy ? smbus::intel::i801::kHstStsBusy : hstSts;
            if (delayedPolls == 2U) {
                delayedPolls = 1U;
                val          = 0U;
            } else if (delayedPolls == 1U) {
                delayedPolls = 0U;
                hstSts       = smbus::intel::i801::kHstStsIntr;
                val          = smbus::intel::i801::kHstStsBusy;
            }
            if (inUse) {
                val = static_cast<uint8_t>(val | smbus::intel::i801::kHstStsInUse);
            } else {
                inUse = true;
            }
            return val;
        }
        if (off == smbus::intel::i801::kRegAuxSts) {
            return auxSts;
        }
        if (off == smbus::intel::i801::kRegAuxCtl) {
            return auxCtl;
        }
        if (off == smbus::intel::i801::kRegHstD0) {
            return hstD0;
        }
        if (off == smbus::intel::i801::kRegHstD1) {
            return hstD1;
        }
        return 0U;
    }

    static void writeByte(uint16_t port, uint8_t value) noexcept
    {
        const uint16_t off = static_cast<uint16_t>(port & 0x1FU);
        if (off == smbus::intel::i801::kRegAuxCtl) {
            auxCtl = value;
            return;
        }
        if (off == smbus::intel::i801::kRegHstSts) {
            hstSts = static_cast<uint8_t>(hstSts & ~(value & smbus::intel::i801::kHstStsClearMask));
            if ((value & smbus::intel::i801::kHstStsInUse) != 0U) {
                inUse = false;
            }
            return;
        }
        if (off == smbus::intel::i801::kRegAuxSts) {
            auxSts = static_cast<uint8_t>(auxSts & ~value);
            return;
        }
        if ((off == smbus::intel::i801::kRegHstCnt) && ((value & smbus::intel::i801::kHstCntStart) != 0U)) {
            if (delayedPolls == 0U) {
                hstSts = stickBusy ? smbus::intel::i801::kHstStsBusy : smbus::intel::i801::kHstStsIntr;
            }
        }
    }
};

struct MockBmcPci {
    static uint32_t readDword(uint16_t) noexcept
    {
        return 0xFFFFFFFFU;
    }

    static void writeDword(uint16_t, uint32_t) noexcept {}
};

} // namespace

int main()
{
    using namespace smbus::intel::i801;

    // 1. Symbolic helper invariants.
    const uint32_t rawBar4 = __VERIFIER_nondet_uint();
    const uint16_t decoded = decodeIoBar4(rawBar4);
    if (decoded != 0U) {
        assert((rawBar4 & 0x01U) != 0U);
        assert((rawBar4 & 0xFFFF0000U) == 0U);
        assert(decoded >= kI801IoApertureBytes);
        assert((decoded & 0x1FU) == 0U);
        assert(static_cast<uint32_t>(decoded) + kI801IoApertureBytes <= 0x10000U);
    }

    const uint8_t rawHostc = __VERIFIER_nondet_uchar();
    const uint8_t clean    = sanitiseHostc(rawHostc);
    assert((clean & kHostcHstEn) != 0U);
    assert((clean & kHostcSmbSmiEn) == 0U);
    assert((clean & kHostcI2cEn) == 0U);

    const uint8_t addr = __VERIFIER_nondet_uchar();
    if (isValidTargetAddress(addr)) {
        assert(addr >= kSmbusMinTargetAddr && addr <= kSmbusMaxTargetAddr);
        const uint8_t encW = encodeTargetAddress(addr, false);
        const uint8_t encR = encodeTargetAddress(addr, true);
        assert((encW >> 1U) == addr && (encW & 1U) == 0U);
        assert((encR >> 1U) == addr && (encR & 1U) == 1U);
    }

    const uint8_t hst    = __VERIFIER_nondet_uchar();
    const uint8_t aux    = __VERIFIER_nondet_uchar();
    const SmbusStatus st = classifyTransferStatus(hst, aux);
    if (((aux & kAuxStsCrcErr) != 0U) || ((hst & kHstStsFailed) != 0U)) {
        assert(st == SmbusStatus::PecOrKillError);
    }

    // 2. Uninitialised driver fails closed on every entry point.
    I801DeviceInfo info {};
    assert(!probeI801Pci<MockBmcPci>(0U, 0x1FU, 3U, info));
    assert(!probeI801Pci<MockBmcPci>(0U, 32U, 0U, info));
    assert(!probeI801Pci<MockBmcPci>(0U, 0U, 8U, info));
    MockBmcIo::reset();
    I801Driver<MockBmcIo, 4U> drv;
    uint8_t byteVal  = 0xAAU;
    uint16_t wordVal = 0xBEEFU;
    SmbusBlockBuffer block {};
    assert(!drv.isInitialized());
    assert(drv.readByteData(0x50U, 0U, byteVal) == SmbusStatus::NotInitialized);
    assert(byteVal == 0U);
    assert(drv.readWordData(0x50U, 0U, wordVal) == SmbusStatus::NotInitialized);
    assert(wordVal == 0U);
    assert(drv.readBlockData(0x50U, 0U, block) == SmbusStatus::NotInitialized);
    assert(!drv.initialize(0x0581U));
    assert(!drv.initialize(0x0000U));

    // 3. Initialised semaphore release, SPD protection, delayed polling, invalid block size, and timeout recovery.
    assert(drv.initialize(0x0580U, true));
    assert(drv.acquireBusSemaphore());
    assert(!drv.acquireBusSemaphore());
    drv.releaseBusSemaphore();
    assert(drv.writeByteData(0x50U, 0x01U, 0x55U) == SmbusStatus::SpdWriteProtected);
    uint8_t oversize[33] {};
    assert(drv.writeBlockData(0x20U, 0x01U, victorios::types::Span<const uint8_t>(oversize, sizeof(oversize)))
        == SmbusStatus::InvalidArgument);

    MockBmcIo::delayedPolls = 2U;
    assert(drv.quickCommand(0x20U, true) == SmbusStatus::Ok);
    assert(MockBmcIo::delayedPolls == 0U);

    MockBmcIo::hstD0 = 33U;
    assert(drv.readBlockData(0x50U, 0x00U, block) == SmbusStatus::DeviceError);
    assert(block.length == 0U);
    assert(MockBmcIo::auxCtl == 0U);

    MockBmcIo::stickBusy = true;
    assert(drv.quickCommand(0x20U, true) == SmbusStatus::Timeout);

#ifdef VICTORIOS_BMC_VACUITY_PROBE
#if defined(CPROVER)
    __CPROVER_assert(0, "VANGUARD_VACUITY_PROBE");
#else
    __ESBMC_assert(0, "VANGUARD_VACUITY_PROBE");
#endif
#endif
    return 0;
}
