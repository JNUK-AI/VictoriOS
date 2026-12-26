#include "victorios/libc/Allocator.hpp"
#include "victorios/libc/StdlibOps.hpp"

#include <assert.h>
#include <stdint.h>

extern "C" size_t __VERIFIER_nondet_ulong(void);
extern "C" int __VERIFIER_nondet_int(void);

namespace {

struct StaticPageMapper {
    void* mapPages(size_t) noexcept
    {
        return nullptr;
    }
    void unmapPages(void*, size_t) noexcept {}
};

} // namespace

static int cmpIntAsc(const void* lhs, const void* rhs, void*) noexcept
{
    const int a = *static_cast<const int*>(lhs);
    const int b = *static_cast<const int*>(rhs);
    return (a > b) - (a < b);
}

int main()
{
    // 1. checkedMulSize prevents size_t multiplication wraparound.
    const size_t nmemb    = __VERIFIER_nondet_ulong();
    const size_t elemSize = __VERIFIER_nondet_ulong();
    size_t product        = 0U;
    if (victorios::libc::checkedMulSize(nmemb, elemSize, product)) {
        if (elemSize != 0U)
            assert(nmemb <= SIZE_MAX / elemSize);
        assert(product == nmemb * elemSize);
    } else {
        assert(elemSize != 0U && nmemb > SIZE_MAX / elemSize);
    }

    // 2. quickSortWithArg produces non-decreasing output for 4 symbolic ints.
    int vals[4] {
        __VERIFIER_nondet_int(),
        __VERIFIER_nondet_int(),
        __VERIFIER_nondet_int(),
        __VERIFIER_nondet_int(),
    };
    victorios::libc::quickSortWithArg(vals, 4U, sizeof(int), cmpIntAsc, nullptr);
    assert(vals[0] <= vals[1]);
    assert(vals[1] <= vals[2]);
    assert(vals[2] <= vals[3]);

    // 3. HeapAllocator null/fail-closed guards and distinct freed tombstone magic.
    static_assert(victorios::libc::kAlignedMagic != victorios::libc::kAlignedFreedMagic,
        "Aligned tombstone magic must differ from active magic");
    StaticPageMapper mapper;
    victorios::libc::HeapAllocator<StaticPageMapper> alloc(mapper);
    alloc.deallocate(nullptr);
    assert(alloc.usableSize(nullptr) == 0U);
    assert(alloc.allocate(64U) == nullptr);

    // 4. Verify StdlibOps integer parser prefix helper and FloatParseOps BigFloat64 representation.
    const char* intCur = "0x1A";
    int intBase        = 0;
    bool intNeg        = false;
    victorios::libc::detail::parseIntPrefix(intCur, intBase, intNeg);
    assert(intBase == 16 && !intNeg && *intCur == '1');
    victorios::libc::BigFloat64 bf {};
    assert(bf.mant == 0ULL && bf.exp2 == 0 && !bf.guard && !bf.sticky);

#ifdef VICTORIOS_BMC_VACUITY_PROBE
#if defined(CPROVER)
    __CPROVER_assert(0, "VANGUARD_VACUITY_PROBE");
#else
    __ESBMC_assert(0, "VANGUARD_VACUITY_PROBE");
#endif
#endif
    return 0;
}
