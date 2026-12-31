// @esbmc-extra-flags: --unsigned-overflow-check
#include "victorios/sys/AppManifest.hpp"

#include <stddef.h>
#include <stdint.h>

extern "C" uint32_t __VERIFIER_nondet_uint(void);

#if defined(__ESBMC__)
extern "C" void __VERIFIER_assert(int condition);
#define VICTORIOS_VERIFY_ASSERT(condition) __VERIFIER_assert(condition)
#elif defined(CPROVER)
#define VICTORIOS_VERIFY_ASSERT(condition) __CPROVER_assert((condition), #condition)
#else
#include <assert.h>
#define VICTORIOS_VERIFY_ASSERT(condition) assert(condition)
#endif

/// @brief Bounded model checking entry point for AppManifest.hpp.
/// @return Zero when every assertion holds.
int main()
{
    VICTORIOS_VERIFY_ASSERT(
        victorios::sys::AppManifestParser::isAllowedSchemaKeyword(victorios::types::StringView("type", 4U)));
    VICTORIOS_VERIFY_ASSERT(victorios::sys::AppManifestParser::isAllowedSchemaKeyword(
        victorios::types::StringView("additionalProperties", 20U)));
    VICTORIOS_VERIFY_ASSERT(
        victorios::sys::AppManifestParser::isAllowedSchemaKeyword(victorios::types::StringView("maxItems", 8U)));
    VICTORIOS_VERIFY_ASSERT(
        !victorios::sys::AppManifestParser::isAllowedSchemaKeyword(victorios::types::StringView("$schema", 7U)));
    VICTORIOS_VERIFY_ASSERT(
        !victorios::sys::AppManifestParser::isAllowedSchemaKeyword(victorios::types::StringView("oneOf", 5U)));

    static constexpr char kSchema[] = "{\"type\":\"object\"}";
    const victorios::types::Span<const uint8_t> schemaSpan(
        static_cast<const uint8_t*>(static_cast<const void*>(kSchema)), sizeof(kSchema) - 1U);
    VICTORIOS_VERIFY_ASSERT(
        victorios::sys::AppManifestParser::validateSchemaKeywords(schemaSpan) == victorios::sys::ManifestError::Ok);

    static constexpr char kBadSchema[] = "{\"$schema\":1}";
    const victorios::types::Span<const uint8_t> badSchemaSpan(
        static_cast<const uint8_t*>(static_cast<const void*>(kBadSchema)), sizeof(kBadSchema) - 1U);
    VICTORIOS_VERIFY_ASSERT(victorios::sys::AppManifestParser::validateSchemaKeywords(badSchemaSpan)
        == victorios::sys::ManifestError::UnsupportedKeyword);

    victorios::sys::AppManifest parsed {};
    const victorios::types::Span<const uint8_t> emptySpan(nullptr, 0U);
    VICTORIOS_VERIFY_ASSERT(victorios::sys::AppManifestParser::parseManifest(emptySpan, parsed)
        == victorios::sys::ManifestError::EmptyInput);

    static constexpr char kEmptyObj[] = "{}";
    const victorios::types::Span<const uint8_t> emptyObjSpan(
        static_cast<const uint8_t*>(static_cast<const void*>(kEmptyObj)), sizeof(kEmptyObj) - 1U);
    VICTORIOS_VERIFY_ASSERT(victorios::sys::AppManifestParser::parseManifest(emptyObjSpan, parsed)
        == victorios::sys::ManifestError::MissingRequired);

    static constexpr char kBadKey[] = "{\"bad\":1}";
    const victorios::types::Span<const uint8_t> badKeySpan(
        static_cast<const uint8_t*>(static_cast<const void*>(kBadKey)), sizeof(kBadKey) - 1U);
    VICTORIOS_VERIFY_ASSERT(victorios::sys::AppManifestParser::parseManifest(badKeySpan, parsed)
        == victorios::sys::ManifestError::UnsupportedKeyword);

    const uint32_t verPick    = __VERIFIER_nondet_uint() & 3U;
    const uint32_t pledgeMask = __VERIFIER_nondet_uint() & 3U;
    const uint8_t proto       = static_cast<uint8_t>(__VERIFIER_nondet_uint() & 3U);
    const uint8_t dir         = static_cast<uint8_t>(__VERIFIER_nondet_uint() & 3U);
    const uint16_t port       = static_cast<uint16_t>(__VERIFIER_nondet_uint() & 3U);
    const bool loopOnly       = (__VERIFIER_nondet_uint() & 1U) != 0U;
    const size_t unveilCount  = static_cast<size_t>(__VERIFIER_nondet_uint() & 31U);

    victorios::sys::AppManifest mut {};
    mut.name[0]     = 'h';
    mut.version     = verPick;
    mut.pledgeMask  = pledgeMask;
    mut.unveilCount = unveilCount;
    for (size_t i = 0U; i < victorios::sys::kMaxManifestUnveils; ++i) {
        mut.unveils[i].path[0]    = '/';
        mut.unveils[i].rightsMask = 1U;
    }
    mut.socketCount             = 1U;
    mut.sockets[0].protocol     = proto;
    mut.sockets[0].direction    = dir;
    mut.sockets[0].port         = port;
    mut.sockets[0].loopbackOnly = loopOnly;

    const victorios::sys::ManifestError res = victorios::sys::AppManifestParser::validate(mut);
    if ((verPick != 1U) || (pledgeMask == 0U)) {
        VICTORIOS_VERIFY_ASSERT(res == victorios::sys::ManifestError::InvalidValue);
    } else if (unveilCount > victorios::sys::kMaxManifestUnveils) {
        VICTORIOS_VERIFY_ASSERT(res == victorios::sys::ManifestError::BoundsExceeded);
    } else {
        const bool sockOk
            = (proto >= 1U) && (proto <= 2U) && (dir >= 1U) && (dir <= 3U) && (port != 0U) && ((dir != 3U) || loopOnly);
        VICTORIOS_VERIFY_ASSERT(
            res == (sockOk ? victorios::sys::ManifestError::Ok : victorios::sys::ManifestError::InvalidValue));
    }

#ifdef VICTORIOS_BMC_VACUITY_PROBE
#if defined(CPROVER)
    __CPROVER_assert(0, "VANGUARD_VACUITY_PROBE");
#else
    __ESBMC_assert(0, "VANGUARD_VACUITY_PROBE");
#endif
#endif

    return 0;
}
