#include "victorios/net/NetSynCookie.hpp"

#include <assert.h>
#include <stdint.h>

extern "C" unsigned int __VERIFIER_nondet_uint();

int main()
{
    const uint8_t key[16] { 1U, 2U, 3U, 4U, 5U, 6U, 7U, 8U };
    const victorios::net::SynTuple tup { 0x0A000202U, 0x0A00020FU, 12345U, 443U };
    assert(victorios::net::computeSynCookie(nullptr, tup, 1U) == 0U);
    assert(!victorios::net::verifySynCookie(nullptr, tup, 0U, 1U));

    const uint32_t cookie = victorios::net::computeSynCookie(key, tup, 5U);
    uint8_t enc[16] {};
    tup.encode(5U, enc);
    assert(enc[15] == 5U);
    assert(victorios::net::verifySynCookie(key, tup, cookie, 5U));
    assert(victorios::net::verifySynCookie(key, tup, cookie, 6U));
    assert(!victorios::net::verifySynCookie(key, tup, cookie ^ 1U, 5U));

    const uint32_t ctr  = __VERIFIER_nondet_uint();
    const uint16_t port = victorios::net::selectRfc6056Port(key, tup, ctr);
    assert((port >= 49152U) && (port <= 65535U));

#ifdef VICTORIOS_BMC_VACUITY_PROBE
#if defined(CPROVER)
    __CPROVER_assert(0, "VANGUARD_VACUITY_PROBE");
#else
    __ESBMC_assert(0, "VANGUARD_VACUITY_PROBE");
#endif
#endif
    return 0;
}
