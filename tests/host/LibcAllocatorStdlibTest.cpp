#include "victorios/libc/Allocator.hpp"
#include "victorios/libc/StdlibOps.hpp"

#include <cfloat>
#include <cstdlib>
#include <cstring>
#include <gtest/gtest.h>
#include <string>
#include <vector>

namespace {

class HostPageMapper {
public:
    void* mapPages(size_t bytes) noexcept
    {
        void* mem = std::aligned_alloc(4096U, bytes);
        if (mem != nullptr) {
            std::memset(mem, 0, bytes);
            mappedCount++;
            totalMappedBytes += bytes;
        }
        return mem;
    }

    void unmapPages(void* ptr, size_t bytes) noexcept
    {
        if (ptr != nullptr) {
            unmappedCount++;
            totalUnmappedBytes += bytes;
            std::free(ptr);
        }
    }

    size_t mappedCount { 0U };
    size_t unmappedCount { 0U };
    size_t totalMappedBytes { 0U };
    size_t totalUnmappedBytes { 0U };
};

class AllocatorEnvAdapter {
public:
    explicit AllocatorEnvAdapter(victorios::libc::HeapAllocator<HostPageMapper>& heap) noexcept
        : heap_(heap)
    {
    }

    void* allocate(size_t bytes) noexcept
    {
        return heap_.allocate(bytes);
    }

    void deallocate(void* ptr) noexcept
    {
        heap_.deallocate(ptr);
    }

private:
    victorios::libc::HeapAllocator<HostPageMapper>& heap_;
};

int cmpInt(const void* a, const void* b)
{
    const int x = *static_cast<const int*>(a);
    const int y = *static_cast<const int*>(b);
    return (x > y) - (x < y);
}

} // namespace

TEST(LibcAllocatorStdlibTest, FallsBackToDirectMappingWhenArenaGrowthFails)
{
    // Mapper that refuses arena-sized (128 KiB) maps but allows page-sized ones.
    class CappedMapper {
    public:
        void* mapPages(size_t bytes) noexcept
        {
            if (bytes > 8192U)
                return nullptr;
            void* mem = std::aligned_alloc(4096U, bytes);
            if (mem != nullptr)
                std::memset(mem, 0, bytes);
            return mem;
        }

        void unmapPages(void* ptr, size_t bytes) noexcept
        {
            (void)bytes;
            std::free(ptr);
        }
    };

    CappedMapper mapper;
    victorios::libc::HeapAllocator<CappedMapper> alloc(mapper);
    // Arena growth (128 KiB) fails, so the small request needs a direct map.
    void* p = alloc.allocate(1000U);
    ASSERT_NE(p, nullptr);
    std::memset(p, 0x5A, 1000U);
    alloc.deallocate(p);
}

TEST(LibcAllocatorStdlibTest, AllocatesCoalescesReallocatesAndAlignsHeapBlocks)
{
    HostPageMapper mapper;
    victorios::libc::HeapAllocator<HostPageMapper> alloc(mapper);

    void* pZero = alloc.allocate(0U);
    ASSERT_NE(pZero, nullptr);
    EXPECT_EQ(reinterpret_cast<uintptr_t>(pZero) % 16U, 0U);
    alloc.deallocate(pZero);
    alloc.deallocate(nullptr);

    void* a = alloc.allocate(64U);
    void* b = alloc.allocate(128U);
    void* c = alloc.allocate(64U);
    ASSERT_NE(a, nullptr);
    ASSERT_NE(b, nullptr);
    ASSERT_NE(c, nullptr);
    EXPECT_GE(alloc.usableSize(b), 128U);

    // Free middle and adjacent blocks to exercise forward + backward coalescing.
    alloc.deallocate(b);
    alloc.deallocate(a);
    alloc.deallocate(c);

    // Reallocate in-place grow and shrink.
    char* r = static_cast<char*>(alloc.allocate(32U));
    ASSERT_NE(r, nullptr);
    std::strcpy(r, "hello-heap");
    r = static_cast<char*>(alloc.reallocate(r, 256U));
    ASSERT_NE(r, nullptr);
    EXPECT_STREQ(r, "hello-heap");
    r = static_cast<char*>(alloc.reallocate(r, 16U));
    ASSERT_NE(r, nullptr);
    EXPECT_EQ(std::memcmp(r, "hello-heap", 10U), 0);
    EXPECT_EQ(alloc.reallocate(r, 0U), nullptr);

    // Zeroed allocation and overflow rejection.
    auto* z = static_cast<uint8_t*>(alloc.allocateZeroed(4U, 32U));
    ASSERT_NE(z, nullptr);
    for (size_t i = 0U; i < 128U; ++i)
        EXPECT_EQ(z[i], 0U);
    alloc.deallocate(z);
    EXPECT_EQ(alloc.allocateZeroed(static_cast<size_t>(-1), 2U), nullptr);

    // Direct large mapping (> 64 KiB).
    void* big = alloc.allocate(100000U);
    ASSERT_NE(big, nullptr);
    EXPECT_EQ(mapper.unmappedCount, 0U);
    alloc.deallocate(big);
    EXPECT_EQ(mapper.unmappedCount, 1U);

    // Aligned allocations.
    void* alignedPtr = nullptr;
    EXPECT_EQ(alloc.alignedAllocate(&alignedPtr, 3U, 64U), 22);
    EXPECT_EQ(alloc.alignedAllocate(&alignedPtr, 64U, 100U), 0);
    ASSERT_NE(alignedPtr, nullptr);
    EXPECT_EQ(reinterpret_cast<uintptr_t>(alignedPtr) % 64U, 0U);
    EXPECT_EQ(alloc.usableSize(alignedPtr), 100U);
    std::memset(alignedPtr, 0xAB, 100U);
    alignedPtr = alloc.reallocate(alignedPtr, 200U);
    ASSERT_NE(alignedPtr, nullptr);
    EXPECT_EQ(static_cast<uint8_t*>(alignedPtr)[99], 0xAB);
    alloc.deallocate(alignedPtr);

    EXPECT_EQ(alloc.alignedAllocate(&alignedPtr, 16U, 32U), 0);
    alloc.deallocate(alignedPtr);
}

TEST(LibcAllocatorStdlibTest, ParsesIntegersAndDoublesWithEdgeCases)
{
    int err   = 0;
    char* end = nullptr;

    EXPECT_EQ(victorios::libc::strToLL("  -42abc", &end, 10, err), -42LL);
    EXPECT_STREQ(end, "abc");
    EXPECT_EQ(victorios::libc::strToLL("0x1f", &end, 0, err), 31LL);
    EXPECT_EQ(victorios::libc::strToLL("077", &end, 0, err), 63LL);
    EXPECT_EQ(victorios::libc::strToLL("0xG", &end, 0, err), 0LL);
    EXPECT_STREQ(end, "xG");
    EXPECT_EQ(victorios::libc::strToLL("none", &end, 10, err), 0LL);
    EXPECT_EQ(victorios::libc::strToLL("99999999999999999999999", &end, 10, err), victorios::libc::kInt64MaxVal);
    EXPECT_EQ(err, victorios::libc::kErrRangePositive);
    err = 0;
    EXPECT_EQ(victorios::libc::strToLL("-99999999999999999999999", &end, 10, err), victorios::libc::kInt64MinVal);
    EXPECT_EQ(err, victorios::libc::kErrRangePositive);

    err = 0;
    EXPECT_EQ(victorios::libc::strToULL("0xdeadbeef", &end, 16, err), 0xDEADBEEFULL);
    EXPECT_EQ(victorios::libc::strToULL("99999999999999999999999", &end, 10, err), victorios::libc::kUint64MaxVal);
    EXPECT_EQ(err, victorios::libc::kErrRangePositive);
    err = 0;
    EXPECT_EQ(victorios::libc::strToLL("12", &end, 99, err), 0LL);
    EXPECT_EQ(err, victorios::libc::kErrInvalPositive);

    err = 0;
    EXPECT_DOUBLE_EQ(victorios::libc::strToDouble(" -12.5e2 ", &end, err), -1250.0);
    EXPECT_DOUBLE_EQ(victorios::libc::strToDouble("3.25e-2", &end, err), 0.0325);
    EXPECT_TRUE(__builtin_isinf(victorios::libc::strToDouble("inf", &end, err)));
    EXPECT_TRUE(__builtin_isnan(victorios::libc::strToDouble("nan(12)", &end, err)));
    err = 0;
    EXPECT_EQ(victorios::libc::strToLL(" +15", &end, 10, err), 15LL);
    EXPECT_EQ(victorios::libc::strToULL(" +25", &end, 10, err), 25ULL);
    EXPECT_DOUBLE_EQ(victorios::libc::strToDouble(nullptr, &end, err), 0.0);
    EXPECT_DOUBLE_EQ(victorios::libc::strToDouble("none", &end, err), 0.0);
    EXPECT_DOUBLE_EQ(victorios::libc::strToDouble("12eX", &end, err), 12.0);
    EXPECT_DOUBLE_EQ(victorios::libc::strToDouble("1e-500", &end, err), 0.0);
    EXPECT_EQ(err, victorios::libc::kErrRangePositive);
}

TEST(LibcAllocatorStdlibTest, ParsesFloatsExactlyWithBignum)
{
    char* end = nullptr;
    int err   = 0;
    // Long decimal round-trip: 0.1 parsed then printed with %.300f must match.
    EXPECT_DOUBLE_EQ(victorios::libc::strToDouble("0.1", &end, err), 0.1);
    // 999-digit fraction starting with 0.111... must round to nearest double.
    {
        std::string s = "0.";
        for (int i = 0; i < 999; ++i)
            s += '1';
        const double v = victorios::libc::strToDouble(s.c_str(), &end, err);
        EXPECT_EQ(*end, '\0');
        EXPECT_DOUBLE_EQ(v, 0.111111111111111111111111111111111111111111111111111111111111);
    }
    // Hex floats.
    EXPECT_DOUBLE_EQ(victorios::libc::strToDouble("0x1p4", &end, err), 16.0);
    EXPECT_DOUBLE_EQ(victorios::libc::strToDouble("0x1.8p1", &end, err), 3.0);
    EXPECT_DOUBLE_EQ(victorios::libc::strToDouble("-0xA.8p-1", &end, err), -5.25);
    // Smallest and largest subnormal doubles.
    EXPECT_DOUBLE_EQ(victorios::libc::strToDouble("4.9406564584124654e-324", &end, err), 4.9406564584124654e-324);
    EXPECT_DOUBLE_EQ(victorios::libc::strToDouble("2.2250738585072014e-308", &end, err), 2.2250738585072014e-308);
    // Overflow and underflow.
    err = 0;
    EXPECT_TRUE(__builtin_isinf(victorios::libc::strToDouble("1e400", &end, err)));
    EXPECT_EQ(err, victorios::libc::kErrRangePositive);
    err = 0;
    EXPECT_DOUBLE_EQ(victorios::libc::strToDouble("1e-400", &end, err), 0.0);
    EXPECT_EQ(err, victorios::libc::kErrRangePositive);
    // Float and long double variants.
    err = 0;
    EXPECT_FLOAT_EQ(victorios::libc::strToFloat("3.14159265", &end, err), 3.14159265f);
    EXPECT_DOUBLE_EQ(
        static_cast<double>(victorios::libc::strToLongDouble("0.1", &end, err)), static_cast<double>(0.1L));
    const long double ld = victorios::libc::strToLongDouble("123456789012345678901234567890.5", &end, err);
    EXPECT_EQ(ld, 1.2345678901234567890123456789e29L);
}

TEST(LibcAllocatorStdlibTest, ParsesFloatEdgeBranchesForCoverage)
{
    char* end = nullptr;
    int err   = 0;
    // Subnormal boundaries for double: below half, at half, above half.
    EXPECT_DOUBLE_EQ(victorios::libc::strToDouble("2.4e-324", &end, err), 0.0);
    EXPECT_DOUBLE_EQ(victorios::libc::strToDouble("2.5e-324", &end, err), 4.9406564584124654e-324);
    // Subnormal rounding up into the normal range (carry into be == 1).
    EXPECT_DOUBLE_EQ(victorios::libc::strToDouble("2.2250738585072011e-308", &end, err), 2.2250738585072014e-308);
    // Float subnormal boundary and overflow.
    err = 0;
    EXPECT_FLOAT_EQ(victorios::libc::strToFloat("7e-46", &end, err), 0.0f);
    EXPECT_FLOAT_EQ(victorios::libc::strToFloat("8e-46", &end, err), 1.4012984643248171e-45f);
    err = 0;
    EXPECT_TRUE(__builtin_isinf(victorios::libc::strToFloat("1e400", &end, err)));
    EXPECT_EQ(err, victorios::libc::kErrRangePositive);
    // Long double subnormal and 64-bit rounding overflow to the next binade.
#if LDBL_MIN_EXP < -16000
    EXPECT_EQ(victorios::libc::strToLongDouble("3.6e-4951", &end, err), 0x1p-16445L);
#endif
    EXPECT_EQ(
        victorios::libc::strToLongDouble("18446744073709551615.9999999999999999", &end, err), 18446744073709551616.0L);
    // Hex float forms: bare "0x", fraction, negative binary exponent.
    EXPECT_DOUBLE_EQ(victorios::libc::strToDouble("0x", &end, err), 0.0);
    EXPECT_EQ(*end, 'x');
    EXPECT_DOUBLE_EQ(victorios::libc::strToDouble("0x.8p1", &end, err), 1.0);
    EXPECT_DOUBLE_EQ(victorios::libc::strToDouble("-0x1.fp-1", &end, err), -0.96875);
    // Extreme exponent clamps.
    err = 0;
    EXPECT_TRUE(__builtin_isinf(victorios::libc::strToDouble("1e5201", &end, err)));
    EXPECT_EQ(err, victorios::libc::kErrRangePositive);
    err = 0;
    EXPECT_DOUBLE_EQ(victorios::libc::strToDouble("1e-6000", &end, err), 0.0);
    EXPECT_EQ(err, victorios::libc::kErrRangePositive);
    // Signed infinity and NaN.
    EXPECT_TRUE(__builtin_isinf(victorios::libc::strToDouble("-inf", &end, err)));
    EXPECT_TRUE(victorios::libc::strToDouble("-inf", &end, err) < 0.0);
    EXPECT_TRUE(__builtin_isnan(victorios::libc::strToDouble("-nan", &end, err)));
    // Tail digits beyond the bignum cap only set the sticky bit.
    {
        std::string s = "0.";
        for (int i = 0; i < 2000; ++i)
            s += (i == 1999) ? '9' : '0';
        EXPECT_DOUBLE_EQ(victorios::libc::strToDouble(s.c_str(), &end, err), 0.0);
        EXPECT_EQ(err, victorios::libc::kErrRangePositive);
    }
    // No digits at all: endptr stays at the start of the input.
    err                  = 0;
    const char* noDigits = "  .e3";
    EXPECT_DOUBLE_EQ(victorios::libc::strToDouble(noDigits, &end, err), 0.0);
    EXPECT_EQ(end, noDigits);
    // Quotient fills the whole 64-bit window: remainder supplies the guard bit.
    EXPECT_DOUBLE_EQ(victorios::libc::strToDouble("9999999999999999999.9", &end, err), 9999999999999999999.9);
    // Rounding carry into the next binade for double.
    EXPECT_DOUBLE_EQ(victorios::libc::strToDouble("0.99999999999999999999", &end, err), 1.0);
    // Long double overflow clamp and float subnormal tie.
    err = 0;
    EXPECT_TRUE(__builtin_isinf(victorios::libc::strToLongDouble("1e5000", &end, err)));
    EXPECT_EQ(err, victorios::libc::kErrRangePositive);
    EXPECT_FLOAT_EQ(victorios::libc::strToFloat("7.0e-46", &end, err), 0.0f);
    EXPECT_FLOAT_EQ(victorios::libc::strToFloat("7.1e-46", &end, err), 1.4012984643248171e-45f);
    // Hex tail beyond the bignum cap only sets the sticky bit.
    {
        std::string s = "0x0.";
        for (int i = 0; i < 1000; ++i)
            s += (i == 999) ? 'f' : '0';
        s += "p0";
        EXPECT_DOUBLE_EQ(victorios::libc::strToDouble(s.c_str(), &end, err), 0.0);
    }
    // Signed, full infinity, hex edge forms, zero mantissa, float/long-double subnormals.
    EXPECT_DOUBLE_EQ(victorios::libc::strToDouble("-1.5", &end, err), -1.5);
    EXPECT_TRUE(__builtin_isinf(victorios::libc::strToDouble("infinity", &end, err)));
    EXPECT_DOUBLE_EQ(victorios::libc::strToDouble("0x1p", &end, err), 1.0);
    EXPECT_EQ(*end, 'p');
    EXPECT_DOUBLE_EQ(victorios::libc::strToDouble("0x0p3", &end, err), 0.0);
    EXPECT_DOUBLE_EQ(victorios::libc::strToDouble("0.0e5", &end, err), 0.0);
    EXPECT_FLOAT_EQ(victorios::libc::strToFloat("1e-44", &end, err), 1e-44f);
#if LDBL_MIN_EXP < -16000
    EXPECT_EQ(victorios::libc::strToLongDouble("1e-4940", &end, err), 1e-4940L);
#endif
    err = 0;
    EXPECT_EQ(victorios::libc::strToLongDouble("1e-5000", &end, err), 0.0L);
    EXPECT_EQ(err, victorios::libc::kErrRangePositive);
    EXPECT_EQ(victorios::libc::strToLongDouble("12.345", &end, err), 12.345L);
}

TEST(LibcAllocatorStdlibTest, SortsSearchesGeneratesPrngAndManagesEnvironment)
{
    int arr[] = { 9, 1, 7, 3, 5, 2, 8, 4, 6, 0 };
    victorios::libc::quickSort(arr, 10U, sizeof(int), cmpInt);
    for (int i = 0; i < 10; ++i)
        EXPECT_EQ(arr[i], i);

    const int key     = 6;
    const void* found = victorios::libc::binarySearch(&key, arr, 10U, sizeof(int), cmpInt);
    ASSERT_NE(found, nullptr);
    EXPECT_EQ(*static_cast<const int*>(found), 6);
    const int missing = 42;
    EXPECT_EQ(victorios::libc::binarySearch(&missing, arr, 10U, sizeof(int), cmpInt), nullptr);

    victorios::libc::PrngState prng;
    prng.seed(123U);
    const int r1 = prng.next();
    const int r2 = prng.next();
    EXPECT_NE(r1, r2);
    prng.seed(123U);
    EXPECT_EQ(prng.next(), r1);

    HostPageMapper mapper;
    victorios::libc::HeapAllocator<HostPageMapper> heap(mapper);
    AllocatorEnvAdapter envAlloc(heap);
    victorios::libc::EnvironmentTable<AllocatorEnvAdapter> env(envAlloc);

    char init0[]    = "HOME=/root";
    char* initial[] = { init0, nullptr };
    env.importInitial(initial);
    EXPECT_STREQ(env.get("HOME"), "/root");

    int err = 0;
    EXPECT_EQ(env.set("FOO", "bar", 1, err), 0);
    EXPECT_STREQ(env.get("FOO"), "bar");
    EXPECT_EQ(env.set("FOO", "baz", 0, err), 0);
    EXPECT_STREQ(env.get("FOO"), "bar");
    EXPECT_EQ(env.set("FOO", "baz", 1, err), 0);
    EXPECT_STREQ(env.get("FOO"), "baz");
    EXPECT_EQ(env.set("BAD=KEY", "v", 1, err), -1);
    EXPECT_EQ(err, victorios::libc::kErrInvalPositive);

    char putEntry[] = "PUTVAR=ok";
    EXPECT_EQ(env.put(putEntry, err), 0);
    EXPECT_STREQ(env.get("PUTVAR"), "ok");

    EXPECT_EQ(env.unset("FOO", err), 0);
    EXPECT_EQ(env.get("FOO"), nullptr);

    for (int i = 0; i < 20; ++i) {
        char k[16] {};
        std::snprintf(k, sizeof(k), "K%d", i);
        EXPECT_EQ(env.set(k, "val", 1, err), 0);
    }
    char replaceOwned[] = "K0=replaced";
    EXPECT_EQ(env.put(replaceOwned, err), 0);
    EXPECT_STREQ(env.get("K0"), "replaced");
    char unsetKey[] = "K1";
    EXPECT_EQ(env.put(unsetKey, err), 0);
    EXPECT_EQ(env.get("K1"), nullptr);
    EXPECT_EQ(env.put(nullptr, err), -1);
    EXPECT_EQ(env.unset("", err), -1);

    EXPECT_EQ(env.clear(), 0);
    ASSERT_NE(env.data(), nullptr);
    EXPECT_EQ(env.data()[0], nullptr);
    EXPECT_EQ(env.get("HOME"), nullptr);

    victorios::libc::EnvironmentTable<AllocatorEnvAdapter> nullEnv(envAlloc);
    nullEnv.importInitial(nullptr);
    EXPECT_EQ(nullEnv.get("ANY"), nullptr);
}

TEST(LibcAllocatorStdlibTest, ReturnsNullAndStaysConsistentUnderTotalExhaustion)
{
    // Mapper that allows a limited budget of bytes, then fails everything.
    class BudgetMapper {
    public:
        void* mapPages(size_t bytes) noexcept
        {
            if (bytes > budgetLeft)
                return nullptr;
            void* mem = std::aligned_alloc(4096U, bytes);
            if (mem == nullptr)
                return nullptr;
            std::memset(mem, 0, bytes);
            budgetLeft -= bytes;
            return mem;
        }

        void unmapPages(void* ptr, size_t bytes) noexcept
        {
            (void)bytes;
            std::free(ptr);
        }

        size_t budgetLeft { 256U * 1024U };
    };

    BudgetMapper mapper;
    victorios::libc::HeapAllocator<BudgetMapper> alloc(mapper);

    // Allocate until failure; every returned pointer must be writable.
    std::vector<void*> ptrs;
    for (;;) {
        void* p = alloc.allocate(4096U);
        if (p == nullptr)
            break;
        std::memset(p, 0xA5, 4096U);
        ptrs.push_back(p);
    }
    // Keep draining free-list fragments until even small allocations fail.
    for (;;) {
        void* p = alloc.allocate(16U);
        if (p == nullptr)
            break;
        ptrs.push_back(p);
    }
    // Budget is exhausted: large allocations must fail cleanly with nullptr.
    EXPECT_EQ(alloc.allocate(8U * 1024U * 1024U), nullptr);
    // realloc of a live pointer under exhaustion must not crash or corrupt.
    ASSERT_FALSE(ptrs.empty());
    void* first = ptrs.front();
    void* r     = alloc.reallocate(first, 8U * 1024U * 1024U);
    EXPECT_EQ(r, nullptr);
    // Original pointer must still be valid after failed realloc.
    std::memset(first, 0x5A, 16U);
    // Freeing everything must not crash.
    for (void* p : ptrs)
        alloc.deallocate(p);
    // After freeing, small allocations work again.
    void* p = alloc.allocate(64U);
    EXPECT_NE(p, nullptr);
    alloc.deallocate(p);
}

TEST(LibcAllocatorStdlibTest, CheckedMulAndQuickSortWithArg)
{
    size_t product = 0U;
    EXPECT_TRUE(victorios::libc::checkedMulSize(8U, 16U, product));
    EXPECT_EQ(product, 128U);
    EXPECT_TRUE(victorios::libc::checkedMulSize(0U, SIZE_MAX, product));
    EXPECT_EQ(product, 0U);
    EXPECT_FALSE(victorios::libc::checkedMulSize(SIZE_MAX, 2U, product));

    auto cmpWithOrder = [](const void* lhs, const void* rhs, void* arg) -> int {
        const int a           = *static_cast<const int*>(lhs);
        const int b           = *static_cast<const int*>(rhs);
        const bool descending = *static_cast<const bool*>(arg);
        if (a == b)
            return 0;
        return descending ? (a < b ? 1 : -1) : (a < b ? -1 : 1);
    };

    int vals[5] { 4, 1, 5, 2, 3 };
    bool desc = false;
    victorios::libc::quickSortWithArg(vals, 5U, sizeof(int), cmpWithOrder, &desc);
    EXPECT_EQ(vals[0], 1);
    EXPECT_EQ(vals[4], 5);

    desc = true;
    victorios::libc::quickSortWithArg(vals, 5U, sizeof(int), cmpWithOrder, &desc);
    EXPECT_EQ(vals[0], 5);
    EXPECT_EQ(vals[4], 1);

    // Null/empty/single-element inputs are safe no-ops.
    victorios::libc::quickSortWithArg(nullptr, 5U, sizeof(int), cmpWithOrder, &desc);
    victorios::libc::quickSortWithArg(vals, 1U, sizeof(int), cmpWithOrder, &desc);
}

TEST(LibcAllocatorStdlibTest, RejectsDoubleFreeAndForgedAlignedMagic)
{
    HostPageMapper mapper;
    victorios::libc::HeapAllocator<HostPageMapper> alloc(mapper);

    void* p = alloc.allocate(64U);
    ASSERT_NE(p, nullptr);
    alloc.deallocate(p);
    alloc.deallocate(p); // Double-free must not corrupt free list.
    EXPECT_EQ(alloc.reallocate(p, 128U), nullptr);

    void* big = alloc.allocate(100000U);
    ASSERT_NE(big, nullptr);
    EXPECT_GE(alloc.usableSize(big), 100000U);
    alloc.deallocate(big);
    alloc.deallocate(big); // Direct-mapped double-free must not touch unmapped pages.
    EXPECT_EQ(mapper.unmappedCount, 1U);
    EXPECT_EQ(alloc.usableSize(big), 0U);
    EXPECT_EQ(alloc.reallocate(big, 128U), nullptr);

    void* aligned = nullptr;
    ASSERT_EQ(alloc.alignedAllocate(&aligned, 64U, 100U), 0);
    ASSERT_NE(aligned, nullptr);
    alloc.deallocate(aligned);
    alloc.deallocate(aligned); // Over-aligned double-free must not corrupt arena headers.
    EXPECT_EQ(alloc.usableSize(aligned), 0U);
    EXPECT_EQ(alloc.reallocate(aligned, 128U), nullptr);

    // Subsequent arena allocations still succeed cleanly after over-aligned double-free.
    void* afterAligned = alloc.allocate(128U);
    ASSERT_NE(afterAligned, nullptr);
    std::memset(afterAligned, 0xA5, 128U);
    alloc.deallocate(afterAligned);

    // Multiple direct allocations track count accurately through mixed free order.
    void* dirA = alloc.allocate(90000U);
    void* dirB = alloc.allocate(95000U);
    ASSERT_NE(dirA, nullptr);
    ASSERT_NE(dirB, nullptr);
    void* smallMid = alloc.allocate(48U);
    ASSERT_NE(smallMid, nullptr);
    alloc.deallocate(smallMid);
    alloc.deallocate(dirA);
    EXPECT_GE(alloc.usableSize(dirB), 95000U);
    alloc.deallocate(dirB);
    EXPECT_EQ(alloc.usableSize(dirB), 0U);

    // Payload bytes matching kAlignedMagic must not fool deallocate().
    auto* normal = static_cast<uint64_t*>(alloc.allocate(64U));
    ASSERT_NE(normal, nullptr);
    normal[0] = 0ULL;
    normal[1] = 0ULL;
    normal[2] = victorios::libc::kAlignedMagic;
    alloc.deallocate(normal + 3); // Not an aligned sub-block; harmlessly ignored.
    alloc.deallocate(normal);
}
