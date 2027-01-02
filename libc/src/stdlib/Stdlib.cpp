#ifndef _DEFAULT_SOURCE
#define _DEFAULT_SOURCE 1
#endif
#include "victorios/libc/StdlibOps.hpp"

#include <errno.h>
#include <inttypes.h>
#include <stdlib.h>
#include <unistd.h>

namespace {

/// @brief Allocator adapter bridging `EnvironmentTable` to `malloc` and `free`.
/// @satisfies POSIX-2024-C17-001-115
class LibcEnvAllocator {
public:
    /// @brief Allocate `bytes` from the C heap.
    /// @param bytes Byte count.
    /// @return Allocated pointer, or `nullptr`.
    void* allocate(size_t bytes) noexcept
    {
        // misra-cpp23-exempt: MISRA-M23-004 (std-byteswap-unreachable) - POSIX C library implementation
        return malloc(bytes);
    }

    /// @brief Free a pointer obtained from `allocate`.
    /// @param ptr Pointer to release.
    void deallocate(void* ptr) noexcept
    {
        // misra-cpp23-exempt: MISRA-M23-004 (std-byteswap-unreachable) - POSIX C library implementation
        free(ptr);
    }
};

/// @brief Global `LibcEnvAllocator` instance.
LibcEnvAllocator g_envAlloc {};

/// @brief Global `EnvironmentTable` managing `environ`.
victorios::libc::EnvironmentTable<LibcEnvAllocator> g_envTable(g_envAlloc);

/// @brief Global pseudo-random generator state.
victorios::libc::PrngState g_prngState {};

/// @brief Import startup `environ` into `g_envTable` before reads or mutations.
/// @satisfies POSIX-2024-C17-001-115
void ensureEnvImported() noexcept
{
    g_envTable.importInitial(environ);
    environ = g_envTable.data();
}

} // namespace

/// @brief Convert string `nptr` to `long`.
/// @param nptr Input numeric string.
/// @param endptr Optional pointer receiving first unparsed byte.
/// @param base Numeric radix (`0` or `2..36`).
/// @return Parsed `long` integer.
/// @satisfies POSIX-2024-C17-001-115
extern "C" long strtol(const char* nptr, char** endptr, int base)
{
    int err        = errno;
    const long val = static_cast<long>(victorios::libc::strToLL(nptr, endptr, base, err));
    errno          = err;
    return val;
}

/// @brief Convert string `nptr` to `long long`.
/// @param nptr Input numeric string.
/// @param endptr Optional pointer receiving first unparsed byte.
/// @param base Numeric radix (`0` or `2..36`).
/// @return Parsed `long long` integer.
/// @satisfies POSIX-2024-C17-001-115
extern "C" long long strtoll(const char* nptr, char** endptr, int base)
{
    int err             = errno;
    const long long val = static_cast<long long>(victorios::libc::strToLL(nptr, endptr, base, err));
    errno               = err;
    return val;
}

/// @brief Convert string `nptr` to `unsigned long`.
/// @param nptr Input numeric string.
/// @param endptr Optional pointer receiving first unparsed byte.
/// @param base Numeric radix (`0` or `2..36`).
/// @return Parsed `unsigned long` integer.
/// @satisfies POSIX-2024-C17-001-115
extern "C" unsigned long strtoul(const char* nptr, char** endptr, int base)
{
    int err                 = errno;
    const unsigned long val = static_cast<unsigned long>(victorios::libc::strToULL(nptr, endptr, base, err));
    errno                   = err;
    return val;
}

/// @brief Convert string `nptr` to `unsigned long long`.
/// @param nptr Input numeric string.
/// @param endptr Optional pointer receiving first unparsed byte.
/// @param base Numeric radix (`0` or `2..36`).
/// @return Parsed `unsigned long long` integer.
/// @satisfies POSIX-2024-C17-001-115
extern "C" unsigned long long strtoull(const char* nptr, char** endptr, int base)
{
    int err                      = errno;
    const unsigned long long val = static_cast<unsigned long long>(victorios::libc::strToULL(nptr, endptr, base, err));
    errno                        = err;
    return val;
}

/// @brief Convert string `nptr` to `intmax_t`.
/// @param nptr Input numeric string.
/// @param endptr Optional pointer receiving first unparsed byte.
/// @param base Numeric radix (`0` or `2..36`).
/// @return Parsed `intmax_t`.
/// @satisfies POSIX-2024-C17-001-115
extern "C" intmax_t strtoimax(const char* nptr, char** endptr, int base)
{
    return static_cast<intmax_t>(strtoll(nptr, endptr, base));
}

/// @brief Convert string `nptr` to `uintmax_t`.
/// @param nptr Input numeric string.
/// @param endptr Optional pointer receiving first unparsed byte.
/// @param base Numeric radix (`0` or `2..36`).
/// @return Parsed `uintmax_t`.
/// @satisfies POSIX-2024-C17-001-115
extern "C" uintmax_t strtoumax(const char* nptr, char** endptr, int base)
{
    return static_cast<uintmax_t>(strtoull(nptr, endptr, base));
}

/// @brief Convert string `nptr` to `int`.
/// @param nptr Input numeric string.
/// @return Parsed `int`.
/// @satisfies POSIX-2024-C17-001-115
extern "C" int atoi(const char* nptr)
{
    return static_cast<int>(strtol(nptr, nullptr, 10));
}

/// @brief Convert string `nptr` to `long`.
/// @param nptr Input numeric string.
/// @return Parsed `long`.
/// @satisfies POSIX-2024-C17-001-115
extern "C" long atol(const char* nptr)
{
    return strtol(nptr, nullptr, 10);
}

/// @brief Convert string `nptr` to `long long`.
/// @param nptr Input numeric string.
/// @return Parsed `long long`.
/// @satisfies POSIX-2024-C17-001-169
extern "C" long long atoll(const char* nptr)
{
    return strtoll(nptr, nullptr, 10);
}

/// @brief Convert string `nptr` to `double`.
/// @param nptr Input numeric string.
/// @param endptr Optional pointer receiving first unparsed byte.
/// @return Parsed `double`.
/// @satisfies POSIX-2024-C17-001-169
extern "C" double strtod(const char* nptr, char** endptr)
{
    int err          = errno;
    const double val = victorios::libc::strToDouble(nptr, endptr, err);
    errno            = err;
    return val;
}

/// @brief Convert string `nptr` to `float`.
/// @param nptr Input numeric string.
/// @param endptr Optional pointer receiving first unparsed byte.
/// @return Parsed `float`.
/// @satisfies POSIX-2024-C17-001-169
extern "C" float strtof(const char* nptr, char** endptr)
{
    int err         = errno;
    const float val = victorios::libc::strToFloat(nptr, endptr, err);
    errno           = err;
    return val;
}

/// @brief Convert string `nptr` to `long double`.
/// @param nptr Input numeric string.
/// @param endptr Optional pointer receiving first unparsed byte.
/// @return Parsed `long double`.
/// @satisfies POSIX-2024-C17-001-169
extern "C" long double strtold(const char* nptr, char** endptr)
{
    int err               = errno;
    const long double val = victorios::libc::strToLongDouble(nptr, endptr, err);
    errno                 = err;
    return val;
}

/// @brief Convert string `nptr` to `long long` under `locale`.
/// @param nptr Input numeric string.
/// @param endptr Optional pointer receiving first unparsed byte.
/// @param base Numeric radix (`0` or `2..36`).
/// @param locale Locale handle (unused for C numeric parsing).
/// @return Parsed `long long` integer.
/// @satisfies POSIX-2024-C17-001-169
extern "C" long long strtoll_l(const char* nptr, char** endptr, int base, void* locale)
{
    (void)locale;
    return strtoll(nptr, endptr, base);
}

/// @brief Convert string `nptr` to `unsigned long long` under `locale`.
/// @param nptr Input numeric string.
/// @param endptr Optional pointer receiving first unparsed byte.
/// @param base Numeric radix (`0` or `2..36`).
/// @param locale Locale handle (unused for C numeric parsing).
/// @return Parsed `unsigned long long` integer.
/// @satisfies POSIX-2024-C17-001-169
extern "C" unsigned long long strtoull_l(const char* nptr, char** endptr, int base, void* locale)
{
    (void)locale;
    return strtoull(nptr, endptr, base);
}

/// @brief Convert string `nptr` to `float` under `locale`.
/// @param nptr Input numeric string.
/// @param endptr Optional pointer receiving first unparsed byte.
/// @param locale Locale handle (unused for C numeric parsing).
/// @return Parsed `float`.
/// @satisfies POSIX-2024-C17-001-169
extern "C" float strtof_l(const char* nptr, char** endptr, void* locale)
{
    (void)locale;
    return strtof(nptr, endptr);
}

/// @brief Convert string `nptr` to `double` under `locale`.
/// @param nptr Input numeric string.
/// @param endptr Optional pointer receiving first unparsed byte.
/// @param locale Locale handle (unused for C numeric parsing).
/// @return Parsed `double`.
/// @satisfies POSIX-2024-C17-001-169
extern "C" double strtod_l(const char* nptr, char** endptr, void* locale)
{
    (void)locale;
    return strtod(nptr, endptr);
}

/// @brief Convert string `nptr` to `long double` under `locale`.
/// @param nptr Input numeric string.
/// @param endptr Optional pointer receiving first unparsed byte.
/// @param locale Locale handle (unused for C numeric parsing).
/// @return Parsed `long double`.
/// @satisfies POSIX-2024-C17-001-169
extern "C" long double strtold_l(const char* nptr, char** endptr, void* locale)
{
    (void)locale;
    return strtold(nptr, endptr);
}

namespace {

/// @brief Shared 48-bit linear congruential state.
uint64_t g_rand48State = 0ULL;

/// @brief Advance the 48-bit state.
/// @satisfies POSIX-2024-C17-001-169
void rand48Advance() noexcept
{
    g_rand48State = (g_rand48State * 0x5DEECE66DULL + 0xBULL) & 0xFFFFFFFFFFFFULL;
}

/// @brief TYPE_3 additive-feedback generator state (glibc-compatible, 31-word ring).
int32_t g_randomR[31] {};
/// @brief Front pointer into the 31-word ring buffer.
int32_t* g_randomF = g_randomR + 3;
/// @brief Rear pointer into the 31-word ring buffer.
int32_t* g_randomRr = g_randomR;
/// @brief Generator seeded flag.
bool g_randomInitialized = false;

/// @brief Advance the TYPE_3 generator one step.
/// @return The next pseudo-random value.
/// @satisfies POSIX-2024-C17-001-173
int32_t randomStep() noexcept
{
    int32_t val = *g_randomF + *g_randomRr;
    *g_randomF  = val;
    ++g_randomF;
    if (g_randomF >= g_randomR + 31)
        g_randomF = g_randomR;
    ++g_randomRr;
    if (g_randomRr >= g_randomR + 31)
        g_randomRr = g_randomR;
    return static_cast<int32_t>(static_cast<uint32_t>(val) >> 1U);
}

/// @brief Initialise the TYPE_3 generator with a seed.
/// @param seed Seed value (0 is treated as 1).
/// @satisfies POSIX-2024-C17-001-173
void randomInit(unsigned seed) noexcept
{
    g_randomR[0] = static_cast<int32_t>(seed);
    for (int i = 1; i < 31; ++i) {
        int32_t hi   = g_randomR[i - 1] / 127773;
        int32_t lo   = g_randomR[i - 1] % 127773;
        int32_t word = 16807 * lo - 2836 * hi;
        if (word < 0)
            word += 2147483647;
        g_randomR[i] = word;
    }
    g_randomF  = g_randomR + 3;
    g_randomRr = g_randomR;
    for (int i = 0; i < 310; ++i)
        (void)randomStep();
}

} // namespace

/// @brief Seed the `random` generator.
/// @param seed Seed value.
/// @satisfies POSIX-2024-C17-001-173
extern "C" void srandom(unsigned seed)
{
    if (seed == 0U)
        seed = 1U;
    g_randomInitialized = true;
    randomInit(seed);
}

/// @brief Pseudo-random `long` in `[0, 2^31)`.
/// @return The pseudo-random value.
/// @satisfies POSIX-2024-C17-001-173
extern "C" long random(void)
{
    if (!g_randomInitialized) {
        g_randomInitialized = true;
        randomInit(1U);
    }
    return static_cast<long>(randomStep());
}

/// @brief Initialise the `random` state array.
/// @param seed Seed value.
/// @param state State buffer of at least 32 bytes.
/// @param n State buffer size in bytes.
/// @return Pointer to the previous state, or `NULL`.
/// @satisfies POSIX-2024-C17-001-173
extern "C" char* initstate(unsigned seed, char* state, size_t n)
{
    if (state == nullptr || n < 32U)
        return nullptr;
    if (!g_randomInitialized) {
        g_randomInitialized = true;
        randomInit(1U);
    }
    // Save current state into the provided buffer, return old state.
    auto* buf = static_cast<int32_t*>(static_cast<void*>(state));
    for (int i = 0; i < 31; ++i)
        buf[i] = g_randomR[i];
    buf[31] = static_cast<int32_t>(g_randomF - g_randomR);
    if (seed == 0U)
        seed = 1U;
    randomInit(seed);
    return state;
}

/// @brief Switch the `random` generator to a given state.
/// @param state State buffer from `initstate`.
/// @return Pointer to the previous state, or `NULL`.
/// @satisfies POSIX-2024-C17-001-170
extern "C" char* setstate(char* state)
{
    if (state == nullptr)
        return nullptr;
    // Swap current state with the provided state buffer.
    auto* buf = static_cast<int32_t*>(static_cast<void*>(state));
    for (int i = 0; i < 31; ++i) {
        int32_t tmp  = g_randomR[i];
        g_randomR[i] = buf[i];
        buf[i]       = tmp;
    }
    const int fOff = static_cast<int>(g_randomF - g_randomR);
    // In the TYPE_3 generator the rear pointer always trails the front
    // pointer by the separation (3), so restoring `f` fixes `r` too.
    g_randomF           = g_randomR + buf[31];
    g_randomRr          = g_randomR + ((buf[31] - 3 + 31) % 31);
    buf[31]             = fOff;
    g_randomInitialized = true;
    return state;
}

/// @brief Pseudo-random `double` in `[0.0, 1.0)`.
/// @return The pseudo-random value.
/// @satisfies POSIX-2024-C17-001-170
extern "C" double drand48(void)
{
    rand48Advance();
    return static_cast<double>(g_rand48State >> 16U) / 281474976710656.0;
}

/// @brief Seed the 48-bit generator.
/// @param seed48 48-bit seed value.
/// @satisfies POSIX-2024-C17-001-170
extern "C" void srand48(long seed48)
{
    g_rand48State = (static_cast<uint64_t>(seed48) & 0xFFFFFFFFFFFFULL) << 16U | 0x330EULL;
}

/// @brief Return the current 48-bit state words.
/// @param xsubi Copy of the three 16-bit state words.
/// @return Pointer to the previous state.
/// @satisfies POSIX-2024-C17-001-170
extern "C" unsigned short* seed48(unsigned short xsubi[3])
{
    static unsigned short prev[3] {};
    if (xsubi != nullptr) {
        prev[0]       = xsubi[0];
        prev[1]       = xsubi[1];
        prev[2]       = xsubi[2];
        g_rand48State = (static_cast<uint64_t>(xsubi[0]) << 32U) | (static_cast<uint64_t>(xsubi[1]) << 16U) | xsubi[2];
    }
    return prev;
}

/// @brief Set the 48-bit generator state.
/// @param xsubi New state words.
/// @satisfies POSIX-2024-C17-001-170
extern "C" void lcong48(unsigned short xsubi[3])
{
    (void)seed48(xsubi);
}

/// @brief Pseudo-random `double` from a 48-bit state.
/// @param xsubi Three 16-bit state words.
/// @return The pseudo-random value in `[0.0, 1.0)`.
/// @satisfies POSIX-2024-C17-001-170
extern "C" double erand48(unsigned short xsubi[3])
{
    (void)seed48(xsubi);
    return drand48();
}

/// @brief Pseudo-random `long` in `[0, 2^31)`.
/// @return The pseudo-random value.
/// @satisfies POSIX-2024-C17-001-170
extern "C" long lrand48(void)
{
    rand48Advance();
    return static_cast<long>(g_rand48State >> 17U);
}

/// @brief Pseudo-random `long` in `[-2^31, 2^31)`.
/// @return The pseudo-random value.
/// @satisfies POSIX-2024-C17-001-170
extern "C" long mrand48(void)
{
    rand48Advance();
    return static_cast<long>(static_cast<int64_t>(g_rand48State >> 17U) << 33 >> 33);
}

/// @brief Pseudo-random `long` in `[0, 2^31)` from a 48-bit state.
/// @param xsubi Three 16-bit state words.
/// @return The pseudo-random value.
/// @satisfies POSIX-2024-C17-001-170
extern "C" long nrand48(unsigned short xsubi[3])
{
    (void)seed48(xsubi);
    rand48Advance();
    return static_cast<long>(g_rand48State >> 17U);
}

/// @brief Pseudo-random `long` in `[0, 2^31)` from a 48-bit state.
/// @param xsubi Three 16-bit state words.
/// @return The pseudo-random value.
/// @satisfies POSIX-2024-C17-001-170
extern "C" long jrand48(unsigned short xsubi[3])
{
    (void)seed48(xsubi);
    rand48Advance();
    return static_cast<long>(static_cast<int64_t>(g_rand48State >> 17U) << 33 >> 33);
}

/// @brief Convert string `nptr` to `double`.
/// @param nptr Input numeric string.
/// @return Parsed `double`.
/// @satisfies POSIX-2024-C17-001-171
extern "C" double atof(const char* nptr)
{
    return strtod(nptr, nullptr);
}

/// @brief Sort `nmemb` elements of `size` bytes using `compar`.
/// @param base Array base pointer.
/// @param nmemb Element count.
/// @param size Byte size of each element.
/// @param compar Comparison callback.
/// @satisfies POSIX-2024-C17-001-171
extern "C" void qsort(void* base, size_t nmemb, size_t size, int (*compar)(const void*, const void*))
{
    victorios::libc::quickSort(base, nmemb, size, compar);
}

/// @brief Comparator callback type for `bsearch`.
using BsearchCmpFn = int (*)(const void*, const void*);

/// @brief Binary-search sorted array `base` for `key`.
/// @param key Key pointer.
/// @param base Sorted array base pointer.
/// @param nmemb Element count.
/// @param size Byte size of each element.
/// @param compar Comparison callback.
/// @return Matching element pointer, or `NULL`.
/// @satisfies POSIX-2024-C17-001-171
extern "C" void* bsearch(const void* key, const void* base, size_t nmemb, size_t size, BsearchCmpFn compar)
{
    return victorios::libc::binarySearch(key, base, nmemb, size, compar);
}

/// @brief Compute absolute value of `int` `j`.
/// @param j Input integer.
/// @return Non-negative magnitude.
/// @satisfies POSIX-2024-C17-001-171
extern "C" int abs(int j)
{
    return j < 0 ? -j : j;
}

/// @brief Compute absolute value of `long` `j`.
/// @param j Input integer.
/// @return Non-negative magnitude.
/// @satisfies POSIX-2024-C17-001-171
extern "C" long labs(long j)
{
    return j < 0L ? -j : j;
}

/// @brief Compute absolute value of `long long` `j`.
/// @param j Input integer.
/// @return Non-negative magnitude.
/// @satisfies POSIX-2024-C17-001-171
extern "C" long long llabs(long long j)
{
    return j < 0LL ? -j : j;
}

/// @brief Compute quotient and remainder of `numer / denom`.
/// @param numer Dividend.
/// @param denom Divisor.
/// @return `div_t` result.
/// @satisfies POSIX-2024-C17-001-171
extern "C" div_t div(int numer, int denom)
{
    return div_t { numer / denom, numer % denom };
}

/// @brief Compute quotient and remainder of `numer / denom` for `long`.
/// @param numer Dividend.
/// @param denom Divisor.
/// @return `ldiv_t` result.
/// @satisfies POSIX-2024-C17-001-171
extern "C" ldiv_t ldiv(long numer, long denom)
{
    return ldiv_t { numer / denom, numer % denom };
}

/// @brief Compute quotient and remainder of `numer / denom` for `long long`.
/// @param numer Dividend.
/// @param denom Divisor.
/// @return `lldiv_t` result.
/// @satisfies POSIX-2024-C17-001-171
extern "C" lldiv_t lldiv(long long numer, long long denom)
{
    return lldiv_t { numer / denom, numer % denom };
}

/// @brief Generate next pseudo-random integer in `[0, RAND_MAX]`.
/// @return Pseudo-random integer.
/// @satisfies POSIX-2024-C17-001-171
extern "C" int rand(void)
{
    return g_prngState.next();
}

/// @brief Seed the pseudo-random number generator.
/// @param seed New generator seed.
/// @satisfies POSIX-2024-C17-001-172
extern "C" void srand(unsigned int seed)
{
    g_prngState.seed(seed);
}

/// @brief Look up value of environment variable `name`.
/// @param name Variable name.
/// @return Value string, or `NULL`.
/// @satisfies POSIX-2024-C17-001-172
extern "C" char* getenv(const char* name)
{
    ensureEnvImported();
    return victorios::libc::unconstChar(g_envTable.get(name));
}

/// @brief Insert or update environment variable `name`.
/// @param name Variable name.
/// @param value Variable value.
/// @param overwrite Non-zero to replace existing entry.
/// @return Zero on success, or `-1`.
/// @satisfies POSIX-2024-C17-001-172
extern "C" int setenv(const char* name, const char* value, int overwrite)
{
    ensureEnvImported();
    int err      = errno;
    const int rc = g_envTable.set(name, value, overwrite, err);
    environ      = g_envTable.data();
    errno        = err;
    return rc;
}

/// @brief Remove environment variable `name`.
/// @param name Variable name.
/// @return Zero on success, or `-1`.
/// @satisfies POSIX-2024-C17-001-172
extern "C" int unsetenv(const char* name)
{
    ensureEnvImported();
    int err      = errno;
    const int rc = g_envTable.unset(name, err);
    environ      = g_envTable.data();
    errno        = err;
    return rc;
}

/// @brief Install caller-owned `NAME=VALUE` environment string.
/// @param string Environment entry string.
/// @return Zero on success, or `-1`.
/// @satisfies POSIX-2024-C17-001-172
extern "C" int putenv(char* string)
{
    ensureEnvImported();
    int err      = errno;
    const int rc = g_envTable.put(string, err);
    environ      = g_envTable.data();
    errno        = err;
    return rc;
}

/// @brief Clear all environment variables.
/// @return Zero on success, or `-1`.
/// @satisfies POSIX-2024-C17-001-172
extern "C" int clearenv(void)
{
    const int rc = g_envTable.clear();
    environ      = g_envTable.data();
    return rc;
}

/// @brief Maximum handlers accepted by `at_quick_exit`.
static constexpr size_t kMaxQuickExitHandlers = 32U;

/// @brief Registered `at_quick_exit` handler slots.
static void (*g_quickExitHandlers[kMaxQuickExitHandlers])(void) {};

/// @brief Number of registered `at_quick_exit` handlers.
static size_t g_quickExitCount = 0U;

/// @brief Comparator callback type for `qsort_r`.
using QsortRCmpFn = int (*)(const void*, const void*, void*);

/// @brief Sort `nmemb` elements with an opaque caller context pointer.
/// @param base Array base pointer.
/// @param nmemb Element count.
/// @param size Byte size of each element.
/// @param compar Comparison callback receiving `arg`.
/// @param arg Opaque caller context pointer.
/// @satisfies POSIX-2024-C17-001-172
extern "C" void qsort_r(void* base, size_t nmemb, size_t size, QsortRCmpFn compar, void* arg)
{
    victorios::libc::quickSortWithArg(base, nmemb, size, compar, arg);
}

/// @brief Register a callback executed by `quick_exit`.
/// @param func Callback function.
/// @return Zero on success, or `-1` when full or null.
/// @satisfies POSIX-2024-C17-001-172
extern "C" int at_quick_exit(void (*func)(void))
{
    if (func == nullptr || g_quickExitCount >= kMaxQuickExitHandlers)
        return -1;
    g_quickExitHandlers[g_quickExitCount++] = func;
    return 0;
}

/// @brief Stop the process after invoking `at_quick_exit` handlers in reverse order.
/// @param status Exit status code.
/// @satisfies POSIX-2024-C17-001-172
extern "C" [[noreturn]] void quick_exit(int status)
{
    while (g_quickExitCount > 0U) {
        auto fn = g_quickExitHandlers[--g_quickExitCount];
        if (fn != nullptr)
            fn();
    }
    _Exit(status);
}
