// @esbmc-extra-flags: --unwind 16 --ir
#include "victorios/hal/Ps2Keyboard.hpp"

#include <assert.h>
#include <stdint.h>

extern "C" uint8_t __VERIFIER_nondet_uchar(void);

using victorios::hal::kPs2QueueCapacity;
using victorios::hal::kPs2ScancodeF23;
using victorios::hal::kPs2ScancodeF23Qemu;
using victorios::hal::Ps2ScancodeDecoder;

int main()
{
    Ps2ScancodeDecoder dec;
    dec.reset();

    // 1. Copilot F23 (0x6D QEMU and 0x6E atkbd) trigger events without leaking text.
    dec.feedScancode(0x2AU);
    dec.feedScancode(0xE0U);
    dec.feedScancode(0x5BU);
    dec.feedScancode(kPs2ScancodeF23Qemu);
    assert(dec.consumeCopilotEvent());
    assert(!dec.consumeCopilotEvent());
    assert(dec.pendingCount() == 0U);
    assert(dec.copilotCount() == 1ULL);

    dec.feedScancode(kPs2ScancodeF23);
    assert(dec.consumeCopilotEvent());
    assert(dec.pendingCount() == 0U);
    assert(dec.copilotCount() == 2ULL);

    // 2. Recorded 10-byte Copilot modifier chord triggers once, suppresses repeats, and re-arms on break.
    dec.reset();
    dec.feedScancode(0x1DU);
    dec.feedScancode(0x2AU);
    dec.feedScancode(0x38U);
    dec.feedScancode(0xE0U);
    dec.feedScancode(0x5BU);
    assert(dec.consumeCopilotEvent());
    assert(!dec.consumeCopilotEvent());
    dec.feedScancode(0xE0U);
    dec.feedScancode(0x5BU);
    assert(!dec.consumeCopilotEvent());
    dec.feedScancode(0x9DU);
    dec.feedScancode(0xAAU);
    dec.feedScancode(0xB8U);
    dec.feedScancode(0xE0U);
    dec.feedScancode(0xDBU);
    assert(dec.pendingCount() == 0U);
    assert(dec.copilotCount() == 1ULL);

    dec.feedScancode(0x1DU);
    dec.feedScancode(0x2AU);
    dec.feedScancode(0x38U);
    dec.feedScancode(0xE0U);
    dec.feedScancode(0x5BU);
    assert(dec.consumeCopilotEvent());
    assert(dec.pendingCount() == 0U);
    assert(dec.copilotCount() == 2ULL);

    // 3. Single symbolic scancode preserves queue bounds and never faults.
    dec.reset();
    const uint8_t sc = __VERIFIER_nondet_uchar();
    dec.feedScancode(sc);
    assert(dec.pendingCount() <= kPs2QueueCapacity);

#ifdef VICTORIOS_BMC_VACUITY_PROBE
#if defined(CPROVER)
    __CPROVER_assert(0, "VANGUARD_VACUITY_PROBE");
#else
    __ESBMC_assert(0, "VANGUARD_VACUITY_PROBE");
#endif
#endif
    return 0;
}
