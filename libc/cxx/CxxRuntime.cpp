#include <charconv>
#include <cstdarg>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <memory>
#include <new>
#include <string>
#include <system_error>

/// @cond LIBCXX_IMPL
/// @brief Global `std::nothrow` tag instance.
/// @satisfies VICTORIOS-CXXABI-005-01
const std::nothrow_t std::nothrow {};
/// @endcond

/// @brief Allocate `size` bytes via `malloc` and return null on failure.
/// @param size Requested allocation size in bytes.
/// @return Allocated pointer, or null on exhaustion.
/// @satisfies VICTORIOS-CXXABI-005-01
void* operator new(std::size_t size, const std::nothrow_t&) noexcept
{
    const std::size_t actual = size == 0U ? 1U : size;
    return std::malloc(actual);
}

/// @brief Allocate `size` bytes via `malloc`, aborting on exhaustion.
/// @param size Requested allocation size in bytes.
/// @return Non-null allocated pointer.
/// @satisfies VICTORIOS-CXXABI-005-01
void* operator new(std::size_t size)
{
    void* ptr = operator new(size, std::nothrow);
    if (ptr == nullptr)
        std::abort();
    return ptr;
}

/// @brief Allocate array storage via `malloc`, aborting on exhaustion.
/// @param size Requested allocation size in bytes.
/// @return Non-null allocated pointer.
/// @satisfies VICTORIOS-CXXABI-005-01
void* operator new[](std::size_t size)
{
    return operator new(size);
}

/// @brief Allocate array storage via `malloc`, returning null on failure.
/// @param size Requested allocation size in bytes.
/// @return Allocated pointer, or null on exhaustion.
/// @satisfies VICTORIOS-CXXABI-005-01
void* operator new[](std::size_t size, const std::nothrow_t&) noexcept
{
    return operator new(size, std::nothrow);
}

/// @brief Allocate aligned storage via `aligned_alloc`, returning null on failure.
/// @param size Requested allocation size in bytes.
/// @param alignment Required alignment in bytes.
/// @return Aligned pointer, or null on failure.
/// @satisfies VICTORIOS-CXXABI-005-01
void* operator new(std::size_t size, std::align_val_t alignment, const std::nothrow_t&) noexcept
{
    const std::size_t align = static_cast<std::size_t>(alignment);
    if ((align == 0U) || ((align & (align - 1U)) != 0U))
        return nullptr;
    const std::size_t raw = size == 0U ? align : size;
    const std::size_t rem = raw & (align - 1U);
    if (rem != 0U) {
        const std::size_t pad = align - rem;
        if (raw > (SIZE_MAX - pad))
            return nullptr;
        return std::aligned_alloc(align, raw + pad);
    }
    return std::aligned_alloc(align, raw);
}

/// @brief Allocate aligned storage, aborting on failure.
/// @param size Requested allocation size in bytes.
/// @param alignment Required alignment in bytes.
/// @return Non-null aligned pointer.
/// @satisfies VICTORIOS-CXXABI-005-01
void* operator new(std::size_t size, std::align_val_t alignment)
{
    void* ptr = operator new(size, alignment, std::nothrow);
    if (ptr == nullptr)
        std::abort();
    return ptr;
}

/// @brief Release memory allocated by `operator new`.
/// @param ptr Pointer to release.
/// @satisfies VICTORIOS-CXXABI-005-05
void operator delete(void* ptr) noexcept
{
    std::free(ptr);
}

/// @brief Release memory with size hint.
/// @param ptr Pointer to release.
/// @param size Allocation size hint (unused).
/// @satisfies VICTORIOS-CXXABI-005-05
void operator delete(void* ptr, std::size_t size) noexcept
{
    (void)size;
    std::free(ptr);
}

/// @brief Release array memory allocated by `operator new[]`.
/// @param ptr Pointer to release.
/// @satisfies VICTORIOS-CXXABI-005-05
void operator delete[](void* ptr) noexcept
{
    std::free(ptr);
}

/// @brief Release array memory with size hint.
/// @param ptr Pointer to release.
/// @param size Allocation size hint (unused).
/// @satisfies VICTORIOS-CXXABI-005-05
void operator delete[](void* ptr, std::size_t size) noexcept
{
    (void)size;
    std::free(ptr);
}

/// @brief Release aligned memory allocated with `std::align_val_t`.
/// @param ptr Pointer to release.
/// @param alignment Alignment hint (unused).
/// @satisfies VICTORIOS-CXXABI-005-05
void operator delete(void* ptr, std::align_val_t alignment) noexcept
{
    (void)alignment;
    std::free(ptr);
}

/// @brief Release aligned memory with size and alignment hints.
/// @param ptr Pointer to release.
/// @param size Allocation size hint (unused).
/// @param alignment Alignment hint (unused).
/// @satisfies VICTORIOS-CXXABI-005-05
void operator delete(void* ptr, std::size_t size, std::align_val_t alignment) noexcept
{
    (void)size;
    (void)alignment;
    std::free(ptr);
}

/// @brief Trap pure virtual function calls by aborting immediately.
/// @satisfies VICTORIOS-CXXABI-005-05
extern "C" [[noreturn]] void __cxa_pure_virtual()
{
    std::fputs("pure virtual method called\n", stderr);
    std::abort();
}

/// @brief Acquire a one-time static local initialisation guard atomically.
/// @param guard Guard word pointer.
/// @return `1` if the caller must run initialisation, or `0` if complete.
/// @satisfies VICTORIOS-CXXABI-005-06
extern "C" int __cxa_guard_acquire(uint64_t* guard)
{
    if (guard == nullptr)
        return 0;
    auto* done = __builtin_bit_cast(uint8_t*, guard);
    for (;;) {
        if (__atomic_load_n(done, __ATOMIC_ACQUIRE) != 0U)
            return 0;
        uint8_t expected = 0U;
        if (__atomic_compare_exchange_n(done + 1U, &expected, 2U, false, __ATOMIC_ACQ_REL, __ATOMIC_ACQUIRE)) {
            if (__atomic_load_n(done, __ATOMIC_ACQUIRE) != 0U) {
                __atomic_store_n(done + 1U, 0U, __ATOMIC_RELEASE);
                return 0;
            }
            return 1;
        }
        asm volatile("pause");
    }
}

/// @brief Mark a static local initialisation guard as completed.
/// @param guard Guard word pointer.
/// @satisfies VICTORIOS-CXXABI-005-06
extern "C" void __cxa_guard_release(uint64_t* guard)
{
    if (guard == nullptr)
        return;
    auto* done = __builtin_bit_cast(uint8_t*, guard);
    __atomic_store_n(done, 1U, __ATOMIC_RELEASE);
    __atomic_store_n(done + 1U, 0U, __ATOMIC_RELEASE);
}

/// @brief Reset a static local initialisation guard after failure.
/// @param guard Guard word pointer.
/// @satisfies VICTORIOS-CXXABI-005-06
extern "C" void __cxa_guard_abort(uint64_t* guard)
{
    if (guard == nullptr)
        return;
    auto* done = __builtin_bit_cast(uint8_t*, guard);
    __atomic_store_n(done + 1U, 0U, __ATOMIC_RELEASE);
}

namespace {

/// @brief Minimal `std::error_category` backed by VictoriOS `strerror`.
/// @satisfies VICTORIOS-CXXABI-005-06
class NativeErrorCategory final : public std::error_category {
public:
    /// @brief Construct named category.
    /// @param catName Static category label.
    explicit constexpr NativeErrorCategory(const char* catName) noexcept
        : m_name(catName)
    {
    }

    /// @brief Return category label string.
    /// @return Static null-terminated label.
    const char* name() const noexcept override
    {
        return m_name;
    }

    /// @brief Format POSIX error code using `strerror`.
    /// @param code Error code integer.
    /// @return Human-readable message string.
    std::string message(int code) const override
    {
        const char* msg = std::strerror(code);
        return msg != nullptr ? std::string(msg) : std::string("unknown error");
    }

private:
    /// @brief Static category identifier string.
    const char* m_name;
};

/// @brief Return true when `val` is prime by bounded odd trial division.
/// @param val Candidate unsigned integer.
/// @return True when prime.
/// @satisfies VICTORIOS-CXXABI-005-06
bool isPrimeNumber(std::size_t val) noexcept
{
    if (val < 2U)
        return false;
    if ((val == 2U) || (val == 3U))
        return true;
    if (((val & 1U) == 0U) || ((val % 3U) == 0U))
        return false;
    for (std::size_t d = 5U; d <= (val / d); d += 6U) {
        if (((val % d) == 0U) || ((val % (d + 2U)) == 0U))
            return false;
    }
    return true;
}

/// @brief Format a floating-point value into `[first, last)` via `snprintf`.
/// @param first Output buffer start.
/// @param last Output buffer end.
/// @param fmt Printf format string.
/// @param value Value to format.
/// @return `to_chars_result` indicating end pointer or overflow error.
/// @satisfies VICTORIOS-CXXABI-005-06
std::to_chars_result formatDoubleChars(char* first, char* last, const char* fmt, double value) noexcept
{
    if ((first == nullptr) || (last == nullptr) || (first >= last))
        return std::to_chars_result { last, std::errc::value_too_large };
    const std::size_t cap = static_cast<std::size_t>(last - first);
    char tmp[384] {};
    const int written = std::snprintf(tmp, sizeof(tmp), fmt, value);
    if ((written < 0) || (static_cast<std::size_t>(written) >= sizeof(tmp))
        || (static_cast<std::size_t>(written) > cap))
        return std::to_chars_result { last, std::errc::value_too_large };
    const std::size_t n = static_cast<std::size_t>(written);
    std::memcpy(first, tmp, n);
    return std::to_chars_result { first + n, std::errc {} };
}

/// @brief Convert a signed integer to `std::string` via stack buffer.
/// @param fmt Printf format specifier.
/// @param value Value to format.
/// @return Formatted decimal string.
/// @satisfies VICTORIOS-CXXABI-005-06
template <class T> std::string formatNumberString(const char* fmt, T value)
{
    char buf[64] {};
    const int n = std::snprintf(buf, sizeof(buf), fmt, value);
    if (n <= 0)
        return std::string("0");
    const std::size_t len = static_cast<std::size_t>(n);
    if (len < sizeof(buf))
        return std::string(buf, len);
    std::string out(len, '\0');
    const int written = std::snprintf(out.data(), out.size() + 1U, fmt, value);
    if (written <= 0)
        return std::string("0");
    if (static_cast<std::size_t>(written) < out.size())
        out.resize(static_cast<std::size_t>(written));
    return out;
}

} // namespace

/// @cond LIBCXX_IMPL
_LIBCPP_BEGIN_NAMESPACE_STD

/// @brief Abort execution after printing a formatted `libc++` diagnostic message.
/// @param fmt Printf-style format string.
/// @satisfies VICTORIOS-CXXABI-005-06
[[noreturn]] void __libcpp_verbose_abort(const char* fmt, ...)
{
    va_list ap;
    va_start(ap, fmt);
    std::vfprintf(stderr, fmt, ap);
    va_end(ap);
    std::fputc('\n', stderr);
    std::abort();
}

/// @brief Abort process cleanly when `std::terminate` is invoked.
/// @satisfies VICTORIOS-CXXABI-005-06
[[noreturn]] void terminate() noexcept
{
    std::abort();
}

/// @brief Return the smallest prime number greater than or equal to `n`.
/// @param n Lower bound for hash table bucket count.
/// @return Prime value `>= n`.
/// @satisfies VICTORIOS-CXXABI-005-06
size_t __next_prime(size_t n)
{
    static constexpr size_t kSmallPrimes[] = {
        2U,
        3U,
        5U,
        7U,
        11U,
        13U,
        17U,
        19U,
        23U,
        29U,
        31U,
        37U,
        41U,
        43U,
        47U,
        53U,
        97U,
        193U,
        389U,
        769U,
        1543U,
        3079U,
        6151U,
        12289U,
        24593U,
        49157U,
        98317U,
    };
    for (size_t prime : kSmallPrimes) {
        if (prime >= n)
            return prime;
    }
    size_t candidate = (n & 1U) == 0U ? (n + 1U) : n;
    while (!isPrimeNumber(candidate))
        candidate += 2U;
    return candidate;
}

// Destroy base error_category object.
error_category::~error_category() noexcept = default;

// Map integer error value to default error_condition.
error_condition error_category::default_error_condition(int ev) const noexcept
{
    return error_condition(ev, *this);
}

// Compare error code against condition inside the same category.
bool error_category::equivalent(int code, const error_condition& condition) const noexcept
{
    return default_error_condition(code) == condition;
}

// Compare error code object against integer condition.
bool error_category::equivalent(const error_code& code, int condition) const noexcept
{
    return (this == &code.category()) && (code.value() == condition);
}

/// @brief Return singleton generic POSIX `error_category`.
const error_category& generic_category() noexcept
{
    static const NativeErrorCategory kCat("generic");
    return kCat;
}

/// @brief Return singleton system POSIX `error_category`.
const error_category& system_category() noexcept
{
    static const NativeErrorCategory kCat("system");
    return kCat;
}

// Return human-readable message for this error_code.
string error_code::message() const
{
    return __cat_->message(__val_);
}

// Destroy base __shared_count reference block.
__shared_count::~__shared_count() = default;

// Destroy base __shared_weak_count reference block.
__shared_weak_count::~__shared_weak_count() = default;

// Decrement weak reference count and destroy block at zero.
void __shared_weak_count::__release_weak() noexcept
{
    if (__libcpp_atomic_refcount_decrement(__shared_weak_owners_) == -1)
        __on_zero_shared_weak();
}

// Return null deleter pointer when run-time type information (RTTI) is disabled.
const void* __shared_weak_count::__get_deleter(const type_info&) const noexcept
{
    return nullptr;
}

/// @brief Convert signed `int` to decimal `std::string`.
string to_string(int val)
{
    return formatNumberString("%d", val);
}

/// @brief Convert unsigned `int` to decimal `std::string`.
string to_string(unsigned int val)
{
    return formatNumberString("%u", val);
}

/// @brief Convert signed `long` to decimal `std::string`.
string to_string(long val)
{
    return formatNumberString("%ld", val);
}

/// @brief Convert unsigned `long` to decimal `std::string`.
string to_string(unsigned long val)
{
    return formatNumberString("%lu", val);
}

/// @brief Convert signed `long long` to decimal `std::string`.
string to_string(long long val)
{
    return formatNumberString("%lld", val);
}

/// @brief Convert unsigned `long long` to decimal `std::string`.
string to_string(unsigned long long val)
{
    return formatNumberString("%llu", val);
}

/// @brief Convert `double` to `std::string`.
string to_string(double val)
{
    return formatNumberString("%.6f", val);
}

/// @brief Convert `std::string` to signed `long long`.
long long stoll(const string& str, size_t* idx, int base)
{
    char* end         = nullptr;
    const long long v = std::strtoll(str.c_str(), &end, base);
    if (idx != nullptr)
        *idx = (end != nullptr) ? static_cast<size_t>(end - str.c_str()) : 0U;
    return v;
}

/// @brief Format `double` into `[first, last)` using compact general format.
to_chars_result to_chars(char* first, char* last, double value)
{
    return formatDoubleChars(first, last, "%.15g", value);
}

/// @brief Format `double` into `[first, last)` selecting requested `chars_format`.
to_chars_result to_chars(char* first, char* last, double value, chars_format fmt)
{
    const char* spec = "%.15g";
    if (fmt == chars_format::fixed)
        spec = "%.6f";
    else if (fmt == chars_format::scientific)
        spec = "%.15e";
    else if (fmt == chars_format::hex)
        spec = "%a";
    return formatDoubleChars(first, last, spec, value);
}

template class basic_string<char>;
template basic_string<char> operator+(const char*, const basic_string<char>&);

_LIBCPP_END_NAMESPACE_STD
/// @endcond
