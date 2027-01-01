// @esbmc-extra-flags: --unwind 34
#include "victorios/arch/x86_64/MachineCheck.hpp"

#include <assert.h>
#include <stddef.h>
#include <stdint.h>

extern "C" uint8_t __VERIFIER_nondet_uchar(void);
extern "C" uint16_t __VERIFIER_nondet_ushort(void);
extern "C" uint64_t __VERIFIER_nondet_ulong(void);

namespace {

struct MockBmcMsr {
    static inline uint64_t cap { 0ULL };
    static inline uint64_t status { 0ULL };

    static uint64_t readMsr(uint32_t msr) noexcept
    {
        if (msr == victorios::arch::x86_64::kMsrMcgCap)
            return cap;
        if (msr == victorios::arch::x86_64::kMsrMcgStatus)
            return 1ULL;
        if ((msr >= victorios::arch::x86_64::kMsrMcBankBase)
            && (((msr - victorios::arch::x86_64::kMsrMcBankBase) & 3U) == 1U))
            return status;
        return 0ULL;
    }

    static void writeMsr(uint32_t msr, uint64_t val) noexcept
    {
        (void)msr;
        (void)val;
    }
};

} // namespace

int main()
{
    using namespace victorios::arch::x86_64;

    const uint8_t bank    = __VERIFIER_nondet_uchar();
    const uint64_t status = __VERIFIER_nondet_ulong();
    const uint64_t addr   = __VERIFIER_nondet_ulong();
    const uint64_t misc   = __VERIFIER_nondet_ulong();

    McaDecodedFault fault {};
    const bool valid = decodeMcaBank(bank, status, addr, misc, fault);
    assert(valid == ((status & kMciStatusVal) != 0ULL));
    if (valid) {
        assert(fault.bank == bank);
        if (!fault.addressValid)
            assert(fault.address == 0ULL);
        if (!fault.miscValid)
            assert(fault.misc == 0ULL);
    } else {
        assert(fault.category == McaFaultCategory::None);
    }

    MockBmcMsr::cap    = __VERIFIER_nondet_ulong();
    MockBmcMsr::status = 0ULL;
    McaScanSummary sum {};
    assert(!scanMcaBanks<MockBmcMsr>(sum));
    assert(sum.bankCount <= kMcaMaxBanks);
    clearCorrectedMcaBanks<MockBmcMsr>(sum.bankCount);

#ifdef VICTORIOS_BMC_VACUITY_PROBE
#if defined(CPROVER)
    __CPROVER_assert(0, "VANGUARD_VACUITY_PROBE");
#else
    __ESBMC_assert(0, "VANGUARD_VACUITY_PROBE");
#endif
#endif
    return 0;
}
