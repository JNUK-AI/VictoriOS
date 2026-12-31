#include "victorios/net/NetFilter.hpp"

#include <assert.h>
#include <stdint.h>

extern "C" unsigned char __VERIFIER_nondet_uchar();
extern "C" unsigned int __VERIFIER_nondet_uint();

int main()
{
    victorios::net::PfState pf {};
    pf.mode = victorios::sys::FirewallDefaultMode::ManifestDefaultDeny;

    const bool inbound = (__VERIFIER_nondet_uchar() & 1U) != 0U;
    const uint32_t bogon[3] { 0x00000001U, 0x0A00020FU, 0x123401BBU };
    assert(victorios::net::evaluatePacketFilter(pf, bogon, 6U, inbound, 1ULL) == victorios::net::PfAction::Drop);

    const uint32_t wan[3] { 0x08080808U, 0x0A00020FU, 0x123401BBU };
    assert(victorios::net::evaluatePacketFilter(pf, wan, 6U, true, 1ULL) == victorios::net::PfAction::Drop);

    const victorios::net::PfRule allow443 { 6U, true, 443U, true };
    assert(victorios::net::bindManifestPinhole(pf, allow443));
    assert(victorios::net::evaluatePacketFilter(pf, wan, 6U, true, 2ULL) == victorios::net::PfAction::Allow);

#ifdef VICTORIOS_BMC_VACUITY_PROBE
#if defined(CPROVER)
    __CPROVER_assert(0, "VANGUARD_VACUITY_PROBE");
#else
    __ESBMC_assert(0, "VANGUARD_VACUITY_PROBE");
#endif
#endif
    return 0;
}
