#include "victorios/sys/ServiceGenerationLoader.hpp"
#include "victorios/sys/ServiceManifestParser.hpp"

#include <assert.h>
#include <stdint.h>

extern "C" unsigned char __VERIFIER_nondet_uchar();

int main()
{
    static constexpr char kMinJson[] = "{\"name\":\"p\",\"version\":2,\"binary\":\"/b\",\"pledge\":[],\"service\":{}}";
    const victorios::types::Span<const uint8_t> minSpan(
        static_cast<const uint8_t*>(static_cast<const void*>(kMinJson)), sizeof(kMinJson) - 1U);

    victorios::sys::ServiceManifest parsed {};
    assert(victorios::sys::ServiceManifestParser::parse(minSpan, parsed) == victorios::sys::ServiceManifestError::Ok);
    assert(parsed.manifestVersion == 2U);

    const victorios::sys::PosturePolicy strict
        = victorios::sys::SecurityPostureParser::resolvePolicy(victorios::sys::PostureId::InternetService);
    victorios::sys::ConfinementBundle conf {};
    assert(victorios::sys::compileServiceConfinement(parsed, strict, conf));

    uint8_t digest[victorios::sys::kServiceDigestBytes] {};
    digest[0] = __VERIFIER_nondet_uchar();
    bool warn = false;
    assert(victorios::sys::verifyServiceBinaryDigest(parsed, strict, digest, warn)
        == victorios::sys::ServiceManifestError::DigestRequired);

    // Exercise ServiceGenerationLoader fail-closed error paths cleanly without multi-service BLAKE3 blowup.
    victorios::sys::ServiceGraph graph;
    uint32_t genId = 0U;
    uint8_t genDigest[32] {};
    assert(victorios::sys::ServiceGenerationLoader::loadBundle(minSpan, strict, graph, genId, genDigest)
        == victorios::sys::GenerationLoadError::InvalidHeader);
    assert(victorios::sys::ServiceGenerationLoader::loadBundle(
               victorios::types::Span<const uint8_t>(), strict, graph, genId, genDigest)
        == victorios::sys::GenerationLoadError::EmptyBundle);

#ifdef VICTORIOS_BMC_VACUITY_PROBE
#if defined(CPROVER)
    __CPROVER_assert(0, "VANGUARD_VACUITY_PROBE");
#else
    __ESBMC_assert(0, "VANGUARD_VACUITY_PROBE");
#endif
#endif
    return 0;
}
