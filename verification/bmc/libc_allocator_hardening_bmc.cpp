#include "victorios/libc/AllocatorHardening.hpp"

#include <assert.h>
#include <stdint.h>

extern "C" unsigned long long __VERIFIER_nondet_ulonglong();

int main()
{
    const uint8_t key[16] { 1U, 2U, 3U, 4U, 5U, 6U, 7U, 8U };
    const uintptr_t raw = static_cast<uintptr_t>(0x400000ULL);
    const uintptr_t sl  = static_cast<uintptr_t>(0x500000ULL);
    const uintptr_t m   = victorios::libc::maskUserNextPtr(raw, key, sl);
    assert(victorios::libc::maskUserNextPtr(m, key, sl) == raw);
    assert(victorios::libc::maskUserNextPtr(raw, nullptr, sl) == raw);

    victorios::libc::UserQuarantineRing ring {};
    ring.reset();
    uintptr_t evicted = 0U;
    assert(!ring.push(0U, evicted));
    assert(ring.push(raw, evicted));
    assert(evicted == 0U && ring.count == 1U);
    uintptr_t popped = 0U;
    assert(ring.drain(popped));
    assert(popped == raw && ring.count == 0U);
    assert(!ring.drain(popped));

    const uint64_t sym = __VERIFIER_nondet_ulonglong();
    assert(!victorios::libc::verifyUserChunkGuard(sym, 0ULL));
    assert(victorios::libc::verifyUserChunkGuard(0xCAFEBABEULL, 0xCAFEBABEULL));
    assert(victorios::libc::allocRandomSlot(sym, 16U) < 16U);

#ifdef VICTORIOS_BMC_VACUITY_PROBE
#if defined(CPROVER)
    __CPROVER_assert(0, "VANGUARD_VACUITY_PROBE");
#else
    __ESBMC_assert(0, "VANGUARD_VACUITY_PROBE");
#endif
#endif
    return 0;
}
