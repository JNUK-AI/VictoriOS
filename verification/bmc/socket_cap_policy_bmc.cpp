#include "victorios/net/SocketCapPolicy.hpp"

#include <assert.h>
#include <stdint.h>

extern "C" unsigned int __VERIFIER_nondet_uint();

int main()
{
    victorios::net::SocketCapTable tbl {};
    const victorios::net::SocketCapRule rule {
        .protocol     = 1U,
        .direction    = victorios::net::SocketDir::Loopback,
        .port         = 8080U,
        .loopbackOnly = true,
    };
    assert(victorios::net::addSocketCapRule(tbl, rule));
    victorios::net::lockSocketCapTable(tbl);
    assert(!victorios::net::addSocketCapRule(tbl, rule));

    const uint32_t ip = __VERIFIER_nondet_uint();
    const bool conn   = victorios::net::allowSocketConnect(tbl, 1U, ip, 8080U);
    assert(conn == (ip == victorios::net::kLoopbackIpv4Host));
    assert(!victorios::net::allowSocketCreate(tbl, 2U));

#ifdef VICTORIOS_BMC_VACUITY_PROBE
#if defined(CPROVER)
    __CPROVER_assert(0, "VANGUARD_VACUITY_PROBE");
#else
    __ESBMC_assert(0, "VANGUARD_VACUITY_PROBE");
#endif
#endif
    return 0;
}
