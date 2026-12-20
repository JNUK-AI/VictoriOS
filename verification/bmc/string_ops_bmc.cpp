#include "victorios/libc/StringOps.hpp"

#include <assert.h>
#include <stdint.h>

extern "C" uint8_t __VERIFIER_nondet_uchar(void);

int main()
{
    // 1. explicitBzero overwrites every byte of a symbolic buffer with zero.
    uint8_t buf[8] {
        __VERIFIER_nondet_uchar(),
        __VERIFIER_nondet_uchar(),
        __VERIFIER_nondet_uchar(),
        __VERIFIER_nondet_uchar(),
        __VERIFIER_nondet_uchar(),
        __VERIFIER_nondet_uchar(),
        __VERIFIER_nondet_uchar(),
        __VERIFIER_nondet_uchar(),
    };
    victorios::libc::explicitBzero(buf, sizeof(buf));
    for (size_t i = 0U; i < sizeof(buf); ++i)
        assert(buf[i] == 0U);

    // Null pointer and zero length are safe no-ops.
    victorios::libc::explicitBzero(nullptr, 8U);
    victorios::libc::explicitBzero(buf, 0U);

    // 2. strNlen never reads past maxLen.
    const char text[4] { 'a', 'b', 'c', 'd' };
    assert(victorios::libc::strNlen(text, 0U) == 0U);
    assert(victorios::libc::strNlen(text, 2U) == 2U);
    assert(victorios::libc::strNlen(text, 4U) == 4U);

#ifdef VICTORIOS_BMC_VACUITY_PROBE
    assert(false);
#endif
    return 0;
}
