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

    const uint8_t symByte = nondet_uchar();
    const uint8_t data[1] { symByte };
    const uint32_t acc = updatePosixCrc32(0U, data, 1U);
    const uint32_t crc = finalizePosixCrc32(acc, 1U);
    const uint8_t flipped[1] { static_cast<uint8_t>(symByte ^ 1U) };
    assert(finalizePosixCrc32(updatePosixCrc32(0U, flipped, 1U), 1U) != crc);
    assert(finalizePosixCrc32(0U, 0U) == 0xFFFFFFFFU);

#ifdef VICTORIOS_BMC_VACUITY_PROBE
#if defined(CPROVER)
    __CPROVER_assert(0, "VANGUARD_VACUITY_PROBE");
#else
    __ESBMC_assert(0, "VANGUARD_VACUITY_PROBE");
#endif
#endif
    return 0;
}
