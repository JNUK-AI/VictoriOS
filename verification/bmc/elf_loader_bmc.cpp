// @esbmc-no-irep2-adjust
// @esbmc-extra-flags: --unwind 20
#include "victorios/elf/AuxVector.hpp"
#include "victorios/elf/DynamicSection.hpp"
#include "victorios/elf/LinkMap.hpp"
#include "victorios/elf/LoaderOps.hpp"
#include "victorios/elf/SymbolHash.hpp"
#include "victorios/elf/UserStack.hpp"

#include <assert.h>
#include <stddef.h>
#include <stdint.h>

extern "C" uint32_t __VERIFIER_nondet_uint(void);
extern "C" uint64_t __VERIFIER_nondet_ulong(void);

int main()
{
    using victorios::elf::AuxEntry;
    using victorios::elf::DynamicInfo;
    using victorios::elf::kAtNull;
    using victorios::elf::LinkMapError;
    using victorios::elf::LinkMapTable;
    using victorios::elf::LoaderError;
    using victorios::elf::LoaderOps;
    using victorios::elf::SymbolHash;
    using victorios::elf::UserStackBuilder;
    using victorios::elf::UserStackRequest;

    // LinkMapTable insertion bounds and lookup determinism.
    LinkMapTable table {};
    const uint64_t symBase = __VERIFIER_nondet_ulong();
    // DynamicSectionParser rejects buffers smaller than one entry safely.
    const uint8_t tinyDyn[4] {};
    DynamicInfo dyn {};
    assert(victorios::elf::DynamicSectionParser::parse(
               victorios::types::Span<const uint8_t>(tinyDyn, sizeof(tinyDyn)), dyn)
        == victorios::elf::DynamicError::BufferTooSmall);
    assert(dyn.strTab == 0ULL && dyn.symTab == 0ULL);
    uint32_t idx = 0U;
    assert(table.add("app", symBase, dyn, 0ULL, idx) == LinkMapError::Ok);
    assert(idx == 0U);
    assert(table.find("app") == 0);
    assert(table.find("missing") == -1);

    // LoaderOps init-order computation succeeds on acyclic single-node graph.
    uint32_t order[victorios::elf::kLinkMapCapacity] {};
    size_t orderCount = 0U;
    assert(LoaderOps::computeInitOrder(table, order, victorios::elf::kLinkMapCapacity, orderCount) == LoaderError::Ok);
    assert(orderCount == 1U && order[0] == 0U);

    // SymbolHash rejects empty/truncated byte spans safely.
    const uint8_t tiny[4] {};
    uint32_t symIdx = 0U;
    const auto hRes = SymbolHash::sysVLookup(
        victorios::types::Span<const uint8_t>(tiny, sizeof(tiny)),
        victorios::types::Span<const uint8_t>(),
        victorios::types::Span<const uint8_t>(),
        "foo",
        symIdx);
    assert(hRes != victorios::elf::HashError::Ok);

    // AuxVector and UserStackBuilder reject null/zero-size buffers safely.
    AuxEntry aux[1] { AuxEntry { kAtNull, 0ULL } };
    UserStackRequest req {};
    req.auxv = victorios::types::Span<const AuxEntry>(aux, 1U);
    uint64_t outRsp = 0ULL;
    assert(!UserStackBuilder::build(req, outRsp));

    const uint32_t symChoice = __VERIFIER_nondet_uint();
    if (symChoice == 1U)
        assert(table.find("other") == -1);

#ifdef VICTORIOS_BMC_VACUITY_PROBE
#if defined(CPROVER)
    __CPROVER_assert(0, "VANGUARD_VACUITY_PROBE");
#else
    __ESBMC_assert(0, "VANGUARD_VACUITY_PROBE");
#endif
#endif
    return 0;
}
