// @esbmc-no-irep2-adjust
// @esbmc-extra-flags: --unwind 10
#include "../../include/victorios/xcu/XcuTextCore.hpp"

#include <assert.h>
#include <stddef.h>
#include <stdint.h>

extern uint8_t nondet_uchar();

int main()
{
    using victorios::xcu::finalizePosixCrc32;
    using victorios::xcu::updatePosixCrc32;

    uint8_t data[2] { nondet_uchar(), nondet_uchar() };
    const uint32_t acc = updatePosixCrc32(0U, data, 2U);
    (void)finalizePosixCrc32(acc, 2U);

#ifdef VICTORIOS_BMC_VACUITY_PROBE
#if defined(CPROVER)
    __CPROVER_assert(0, "VANGUARD_VACUITY_PROBE");
#else
    __ESBMC_assert(0, "VANGUARD_VACUITY_PROBE");
#endif
#endif
    return 0;
}
