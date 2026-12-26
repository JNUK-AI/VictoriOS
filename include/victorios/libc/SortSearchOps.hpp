#pragma once

#include "victorios/libc/StringOps.hpp"
#include "victorios/types/Freestanding.hpp"

#include <stddef.h>
#include <stdint.h>

#ifndef VICTORIOS_ALLOW_UNSIGNED_WRAP
#if defined(__clang__)
#define VICTORIOS_ALLOW_UNSIGNED_WRAP [[clang::no_sanitize("unsigned-integer-overflow")]]
#else
#define VICTORIOS_ALLOW_UNSIGNED_WRAP
#endif
#endif

/// @brief Freestanding `BigInt`, sorting, binary search, `PRNG`, and environment table helpers.
namespace victorios::libc {

/// @brief Positive `EINVAL` error code.
inline constexpr int kErrInvalPositive = 22;

/// @brief Positive `ENOMEM` error code.
inline constexpr int kErrNomemPositive = 12;

/// @brief Positive `ERANGE` error code.
inline constexpr int kErrRangePositive = 34;

/// @brief Maximum `int64_t` value.
inline constexpr int64_t kInt64MaxVal = 9223372036854775807LL;

/// @brief Minimum `int64_t` value.
inline constexpr int64_t kInt64MinVal = (-9223372036854775807LL - 1LL);

/// @brief Maximum `uint64_t` value.
inline constexpr uint64_t kUint64MaxVal = 18446744073709551615ULL;

/// @brief Convert ASCII character `ch` to a numeric digit in `base`, or `-1` when invalid.
/// @param ch Input character.
/// @param base Numeric radix (`2..36`).
/// @return Digit value (`0..base-1`), or `-1`.
/// @satisfies POSIX-2024-C17-002-05
constexpr int digitValue(char ch, int base) noexcept
{
    int v = -1;
    if ((ch >= '0') && (ch <= '9'))
        v = ch - '0';
    else if ((ch >= 'a') && (ch <= 'z'))
        v = (ch - 'a') + 10;
    else if ((ch >= 'A') && (ch <= 'Z'))
        v = (ch - 'A') + 10;
    return ((v >= 0) && (v < base)) ? v : -1;
}

/// @brief Internal integer-parsing helpers for `StdlibOps.hpp`.
namespace detail {

/// @brief Store `pos` into optional POSIX `endptr` output.
/// @param endptr Optional caller end-pointer slot.
/// @param pos Pointer into the input string.
/// @satisfies POSIX-2024-C17-002-05
inline void setEndPtr(char** endptr, const char* pos) noexcept
{
    if (endptr != nullptr)
        *endptr = unconstChar(pos);
}
// else: intentionally unhandled

} // namespace detail

/// @brief Limb count of the fixed big-integer used by float parsing (22400 bits).
inline constexpr size_t kBigLimbs = 700U;

/// @brief Fixed-size little-endian big unsigned integer for exact float parsing.
/// @satisfies POSIX-2024-C17-002-05
struct BigInt {
    /// @brief 32-bit limbs, least significant first.
    uint32_t limb[kBigLimbs] {};
    /// @brief Count of significant limbs (`0` means the value is zero).
    size_t len { 0U };
};

/// @brief Test whether a big integer is zero.
/// @param a Big integer to test.
/// @return True when all limbs are zero.
/// @satisfies POSIX-2024-C17-002-05
constexpr bool bigIsZero(const BigInt& a) noexcept
{
    return a.len == 0U;
}

/// @brief Multiply a big integer by a small factor and add a digit, in place.
/// @param a Big integer accumulator.
/// @param mul Small multiplier (for example 10 or 16).
/// @param add Small addend (a single digit).
/// @satisfies POSIX-2024-C17-002-05
constexpr void bigMulAdd(BigInt& a, uint32_t mul, uint32_t add) noexcept
{
    uint64_t carry = add;
    for (size_t i = 0U; i < a.len; ++i) {
        const uint64_t cur = static_cast<uint64_t>(a.limb[i]) * mul + carry;
        a.limb[i]          = static_cast<uint32_t>(cur & 0xFFFFFFFFULL);
        carry              = cur >> 32U;
    }
    while (carry != 0ULL) {
        a.limb[a.len++] = static_cast<uint32_t>(carry & 0xFFFFFFFFULL);
        carry >>= 32U;
    }
}

/// @brief Count significant bits of a big integer.
/// @param a Big integer.
/// @return Bit length (`0` when zero).
/// @satisfies POSIX-2024-C17-002-05
constexpr size_t bigBitLen(const BigInt& a) noexcept
{
    if (a.len == 0U)
        return 0U;
    uint32_t top = a.limb[a.len - 1U];
    size_t bits  = 32U;
    while ((top & 0x80000000U) == 0U) {
        top <<= 1U;
        --bits;
    }
    return (a.len - 1U) * 32U + bits;
}

/// @brief Compare two big integers.
/// @param a First big integer.
/// @param b Second big integer.
/// @return Negative, zero, or positive like `a - b`.
/// @satisfies POSIX-2024-C17-002-05
constexpr int bigCmp(const BigInt& a, const BigInt& b) noexcept
{
    if (a.len != b.len)
        return a.len < b.len ? -1 : 1;
    for (size_t i = a.len; i > 0U; --i) {
        const size_t idx = i - 1U;
        if (a.limb[idx] != b.limb[idx])
            return a.limb[idx] < b.limb[idx] ? -1 : 1;
    }
    return 0;
}

/// @brief Subtract `b` from `a` in place; requires `a >= b`.
/// @param a Minuend (modified).
/// @param b Subtrahend.
/// @satisfies POSIX-2024-C17-002-05
constexpr void bigSub(BigInt& a, const BigInt& b) noexcept
{
    uint64_t borrow = 0ULL;
    for (size_t i = 0U; i < a.len; ++i) {
        const uint64_t sub = (i < b.len ? static_cast<uint64_t>(b.limb[i]) : 0ULL) + borrow;
        const uint64_t lhs = static_cast<uint64_t>(a.limb[i]);
        if (lhs >= sub) {
            a.limb[i] = static_cast<uint32_t>(lhs - sub);
            borrow    = 0ULL;
        } else {
            a.limb[i] = static_cast<uint32_t>((0x100000000ULL + lhs) - sub);
            borrow    = 1ULL;
        }
    }
    while ((a.len > 0U) && (a.limb[a.len - 1U] == 0U))
        --a.len;
}

/// @brief Schoolbook big-integer multiplication: `out = a * b`.
/// @param out Product (must not alias inputs).
/// @param a First factor.
/// @param b Second factor.
/// @satisfies POSIX-2024-C17-002-05
constexpr void bigMul(BigInt& out, const BigInt& a, const BigInt& b) noexcept
{
    out = BigInt {};
    if (bigIsZero(a) || bigIsZero(b))
        return;
    for (size_t i = 0U; i < a.len; ++i) {
        uint64_t carry = 0ULL;
        for (size_t j = 0U; j < b.len; ++j) {
            const size_t k = i + j;
            if (k >= kBigLimbs)
                break;
            const uint64_t cur = static_cast<uint64_t>(a.limb[i]) * b.limb[j] + out.limb[k] + carry;
            out.limb[k]        = static_cast<uint32_t>(cur & 0xFFFFFFFFULL);
            carry              = cur >> 32U;
        }
        size_t k = i + b.len;
        while ((carry != 0ULL) && (k < kBigLimbs)) {
            const uint64_t cur = static_cast<uint64_t>(out.limb[k]) + carry;
            out.limb[k]        = static_cast<uint32_t>(cur & 0xFFFFFFFFULL);
            carry              = cur >> 32U;
            ++k;
        }
    }
    out.len = a.len + b.len;
    while ((out.len > 0U) && (out.limb[out.len - 1U] == 0U))
        --out.len;
    if (out.len > kBigLimbs)
        out.len = kBigLimbs;
}

/// @brief Compute `10^e` as a big integer for `e >= 0`.
/// @param e Non-negative decimal exponent.
/// @return `10^e`.
/// @satisfies POSIX-2024-C17-002-05
constexpr BigInt bigPow10(int e) noexcept
{
    BigInt result {};
    result.limb[0] = 1U;
    result.len     = 1U;
    BigInt base {};
    base.limb[0] = 10U;
    base.len     = 1U;
    while (e > 0) {
        if ((static_cast<unsigned int>(e) & 1U) != 0) {
            BigInt tmp {};
            bigMul(tmp, result, base);
            result = tmp;
        }
        e = static_cast<int>(static_cast<unsigned int>(e) >> 1U);
        if (e > 0) {
            BigInt tmp {};
            bigMul(tmp, base, base);
            base = tmp;
        }
    }
    return result;
}

/// @brief Divide `a` by `b`, producing quotient and remainder (bit-by-bit long division).
/// @param a Dividend.
/// @param b Divisor (must be non-zero).
/// @param quot Output quotient.
/// @param rem Output remainder.
/// @satisfies POSIX-2024-C17-002-09
constexpr void bigDivMod(const BigInt& a, const BigInt& b, BigInt& quot, BigInt& rem) noexcept
{
    quot              = BigInt {};
    rem               = BigInt {};
    const size_t bits = bigBitLen(a);
    for (size_t i = bits; i > 0U; --i) {
        const size_t idx = i - 1U;
        // rem = rem * 2 + bit_i(a)
        uint32_t carry = (a.limb[idx / 32U] >> (idx % 32U)) & 1U;
        for (size_t j = 0U; j < rem.len; ++j) {
            const uint32_t next = rem.limb[j] >> 31U;
            rem.limb[j]         = (rem.limb[j] << 1U) | carry;
            carry               = next;
        }
        if (carry != 0U)
            rem.limb[rem.len++] = carry;
        if (bigCmp(rem, b) >= 0) {
            bigSub(rem, b);
            const size_t qi = idx / 32U;
            if (qi >= quot.len) {
                for (size_t z = quot.len; z < qi; ++z)
                    quot.limb[z] = 0U;
                quot.len = qi + 1U;
            }
            quot.limb[qi] |= (1U << (idx % 32U));
        }
    }
    while ((quot.len > 0U) && (quot.limb[quot.len - 1U] == 0U))
        --quot.len;
}

/// @brief Shift a big integer left by `s` bits, in place (truncating on overflow).
/// @param a Big integer to shift.
/// @param s Number of bits to shift.
/// @satisfies POSIX-2024-C17-002-09
constexpr void bigShl(BigInt& a, size_t s) noexcept
{
    if (a.len == 0U)
        return;
    const size_t limbShift  = s / 32U;
    const unsigned bitShift = static_cast<unsigned>(s % 32U);
    if (limbShift >= kBigLimbs) {
        a = BigInt {};
        return;
    }
    const size_t oldLen = a.len;
    for (size_t i = oldLen; i > 0U; --i) {
        const size_t idx = i - 1U;
        const uint32_t v = a.limb[idx];
        a.limb[idx]      = 0U;
        const size_t dst = idx + limbShift;
        if (bitShift == 0U) {
            if (dst < kBigLimbs)
                a.limb[dst] = v;
        } else {
            if (dst < kBigLimbs)
                a.limb[dst] |= v << bitShift;
            if (dst + 1U < kBigLimbs)
                a.limb[dst + 1U] |= v >> (32U - bitShift);
        }
    }
    size_t newLen = oldLen + limbShift + ((bitShift != 0U) ? 1U : 0U);
    if (newLen > kBigLimbs)
        newLen = kBigLimbs;
    a.len = newLen;
    while ((a.len > 0U) && (a.limb[a.len - 1U] == 0U))
        --a.len;
}

/// @brief Swap `elemSize` bytes between buffers `a` and `b`.
/// @param a First element pointer.
/// @param b Second element pointer.
/// @param elemSize Byte size of each element.
/// @satisfies POSIX-2024-C17-002-09
inline void swapBytes(uint8_t* a, uint8_t* b, size_t elemSize) noexcept
{
    if (a == b)
        return;
    for (size_t i = 0U; i < elemSize; ++i) {
        const uint8_t tmp = a[i];
        a[i]              = b[i];
        b[i]              = tmp;
    }
}

/// @brief Three-way element comparator callback for `quickSort` and `binarySearch`.
using CompareFn = int (*)(const void*, const void*);
/// @brief Re-entrant element comparator callback with opaque caller context.
using CompareArgFn = int (*)(const void*, const void*, void*);

/// @brief Restore max-heap property rooted at `root` for `count` elements.
/// @param base Array base pointer.
/// @param root Root index.
/// @param count Heap element count.
/// @param elemSize Element byte size.
/// @param compar Comparison callback.
/// @satisfies POSIX-2024-C17-002-09
inline void siftDown(uint8_t* base, size_t root, size_t count, size_t elemSize, CompareFn compar) noexcept
{
    for (;;) {
        size_t child = root * 2U + 1U;
        if (child >= count)
            break;
        if ((child + 1U < count) && (compar(base + child * elemSize, base + (child + 1U) * elemSize) < 0))
            ++child;
        if (compar(base + root * elemSize, base + child * elemSize) >= 0)
            break;
        swapBytes(base + root * elemSize, base + child * elemSize, elemSize);
        root = child;
    }
}

/// @brief Sort `nmemb` elements of `elemSize` bytes in-place using heapsort.
/// @param base Array base pointer.
/// @param nmemb Element count.
/// @param elemSize Element byte size.
/// @param compar Three-way comparison function.
/// @satisfies POSIX-2024-C17-002-09
// misra-cpp23-exempt: MISRA-M23-020 (constexpr-cpp23) - mutates base through pointer, reference, or compound operator
inline void quickSort(void* base, size_t nmemb, size_t elemSize, CompareFn compar) noexcept
{
    if ((base == nullptr) || (compar == nullptr) || (nmemb < 2U) || (elemSize == 0U))
        return;
    auto* bytes = static_cast<uint8_t*>(base);
    for (size_t start = nmemb / 2U; start > 0U; --start)
        siftDown(bytes, start - 1U, nmemb, elemSize, compar);
    for (size_t end = nmemb - 1U; end > 0U; --end) {
        swapBytes(bytes, bytes + end * elemSize, elemSize);
        siftDown(bytes, 0U, end, elemSize, compar);
    }
}

/// @brief Search a sorted array of `nmemb` elements for `key`.
/// @param key Key pointer passed as first argument to `compar`.
/// @param base Sorted array base pointer.
/// @param nmemb Element count.
/// @param elemSize Element byte size.
/// @param compar Three-way comparison function.
/// @return Matching element pointer, or `nullptr` when absent.
/// @satisfies POSIX-2024-C17-002-09
inline void* binarySearch(const void* key, const void* base, size_t nmemb, size_t elemSize, CompareFn compar) noexcept
{
    if ((key == nullptr) || (base == nullptr) || (compar == nullptr) || (elemSize == 0U))
        return nullptr;
    const auto* bytes = static_cast<const uint8_t*>(base);
    size_t lo         = 0U;
    size_t hi         = nmemb;
    while (lo < hi) {
        const size_t mid    = lo + (hi - lo) / 2U;
        const uint8_t* elem = bytes + mid * elemSize;
        const int cmp       = compar(key, elem);
        if (cmp == 0)
            return unconstByte(elem);
        if (cmp < 0)
            hi = mid;
        else
            lo = mid + 1U;
    }
    return nullptr;
}

/// @brief Deterministic 64-bit linear congruential pseudo-random generator.
/// @satisfies POSIX-2024-C17-002-09
class PrngState {
public:
    /// @brief Reset the generator seed.
    /// @param s New seed value.
    void seed(unsigned int s) noexcept
    {
        state_ = (s == 0U) ? 1ULL : static_cast<uint64_t>(s);
    }

    /// @brief Generate the next non-negative 31-bit pseudo-random integer.
    /// @return Value in `[0, 2147483647]`.
    VICTORIOS_ALLOW_UNSIGNED_WRAP
    int next() noexcept
    {
        state_ = state_ * 6364136223846793005ULL + 1ULL;
        return static_cast<int>((state_ >> 33U) & 0x7FFFFFFFULL);
    }

private:
    /// @brief Internal 64-bit generator state.
    uint64_t state_ { 1ULL };
};

/// @brief Concept defining heap allocation operations for `EnvironmentTable`.
/// @tparam T Allocator wrapper type.
template <typename T>
concept EnvAllocator = requires(T alloc, void* ptr, size_t bytes) {
    { alloc.allocate(bytes) } -> victorios::types::SameAs<void*>;
    { alloc.deallocate(ptr) } -> victorios::types::SameAs<void>;
};

/// @brief Dynamic `NAME=VALUE` process environment table synchronised with `environ`.
/// @tparam Alloc Allocator satisfying `EnvAllocator`.
/// @satisfies POSIX-2024-C17-002-09
template <EnvAllocator Alloc> class EnvironmentTable {
public:
    /// @brief Construct an `EnvironmentTable` using `alloc`.
    /// @param alloc Heap allocator backend.
    explicit EnvironmentTable(Alloc& alloc) noexcept
        : alloc_(alloc)
    {
    }

    /// @brief Import entries from an initial startup `envp` vector once.
    /// @param initialEnv Null-terminated startup environment array, or `nullptr`.
    // misra-cpp23-exempt: MISRA-M23-020 (constexpr-cpp23) - stores or mutates non-const initialEnv handle
    void importInitial(char** initialEnv) noexcept
    {
        if (initialized_)
            return;
        initialized_ = true;
        if (!ensureCapacity(8U))
            return;
        entries_[0] = nullptr;
        count_      = 0U;
        if (initialEnv == nullptr)
            return;
        for (size_t i = 0U; initialEnv[i] != nullptr; ++i) {
            if (!ensureCapacity(count_ + 2U))
                return;
            entries_[count_] = initialEnv[i];
            owned_[count_]   = false;
            ++count_;
            entries_[count_] = nullptr;
        }
    }

    /// @brief Look up environment variable `name`.
    /// @param name Variable name without `=`.
    /// @return Value substring after `=`, or `nullptr` when missing.
    const char* get(const char* name) const noexcept
    {
        if ((name == nullptr) || (*name == '\0') || (strChr(name, '=') != nullptr))
            return nullptr;
        const size_t nlen = strLen(name);
        for (size_t i = 0U; i < count_; ++i) {
            if ((entries_[i] != nullptr) && (strNcmp(entries_[i], name, nlen) == 0) && (entries_[i][nlen] == '='))
                return entries_[i] + nlen + 1U;
        }
        return nullptr;
    }

    /// @brief Insert or update `name=value` in the environment table.
    /// @param name Variable name without `=`.
    /// @param value Variable value string.
    /// @param overwrite Non-zero to replace existing entries.
    /// @param outErrno Positive `errno` output on invalid input or `ENOMEM`.
    /// @return Zero on success, or `-1` on failure.
    int set(const char* name, const char* value, int overwrite, int& outErrno) noexcept
    {
        if ((name == nullptr) || (*name == '\0') || (strChr(name, '=') != nullptr) || (value == nullptr)) {
            outErrno = kErrInvalPositive;
            return -1;
        }
        const size_t idx = findIndex(name);
        if ((idx < count_) && (overwrite == 0))
            return 0;

        const size_t nlen = strLen(name);
        const size_t vlen = strLen(value);
        auto* pair        = static_cast<char*>(alloc_.allocate(nlen + 1U + vlen + 1U));
        if (pair == nullptr) {
            outErrno = kErrNomemPositive;
            return -1;
        }
        // misra-cpp23-exempt: MISRA-M23-039 (best-effort-cleanup) - bounded copy into pre-validated destination buffer
        (void)memCpy(pair, name, nlen);
        pair[nlen] = '=';
        // misra-cpp23-exempt: MISRA-M23-039 (best-effort-cleanup) - bounded copy into pre-validated destination buffer
        (void)memCpy(pair + nlen + 1U, value, vlen + 1U);

        if (idx < count_) {
            if (owned_[idx])
                alloc_.deallocate(entries_[idx]);
            entries_[idx] = pair;
            owned_[idx]   = true;
            return 0;
        }
        if (!ensureCapacity(count_ + 2U)) {
            alloc_.deallocate(pair);
            outErrno = kErrNomemPositive;
            return -1;
        }
        entries_[count_] = pair;
        owned_[count_]   = true;
        ++count_;
        entries_[count_] = nullptr;
        return 0;
    }

    /// @brief Remove all entries matching `name`.
    /// @param name Variable name without `=`.
    /// @param outErrno Positive `errno` output on invalid name.
    /// @return Zero on success, or `-1` on failure.
    int unset(const char* name, int& outErrno) noexcept
    {
        if ((name == nullptr) || (*name == '\0') || (strChr(name, '=') != nullptr)) {
            outErrno = kErrInvalPositive;
            return -1;
        }
        const size_t nlen = strLen(name);
        size_t i          = 0U;
        while (i < count_) {
            if ((entries_[i] != nullptr) && (strNcmp(entries_[i], name, nlen) == 0) && (entries_[i][nlen] == '=')) {
                if (owned_[i])
                    alloc_.deallocate(entries_[i]);
                for (size_t j = i; j + 1U < count_; ++j) {
                    entries_[j] = entries_[j + 1U];
                    owned_[j]   = owned_[j + 1U];
                }
                --count_;
                entries_[count_] = nullptr;
            } else {
                ++i;
            }
        }
        return 0;
    }

    /// @brief Install caller-owned `NAME=VALUE` string directly or unset when `=` is absent.
    /// @param entry Caller string pointer.
    /// @param outErrno Positive `errno` output on error.
    /// @return Zero on success, or `-1` on error.
    int put(char* entry, int& outErrno) noexcept
    {
        if (entry == nullptr) {
            outErrno = kErrInvalPositive;
            return -1;
        }
        const char* eq = strChr(entry, '=');
        if (eq == nullptr)
            return unset(entry, outErrno);
        const size_t nlen = static_cast<size_t>(eq - entry);
        size_t idx        = count_;
        for (size_t i = 0U; i < count_; ++i) {
            if ((entries_[i] != nullptr) && (strNcmp(entries_[i], entry, nlen) == 0) && (entries_[i][nlen] == '=')) {
                idx = i;
                break;
            }
        }
        if (idx < count_) {
            if (owned_[idx])
                alloc_.deallocate(entries_[idx]);
            entries_[idx] = entry;
            owned_[idx]   = false;
            return 0;
        }
        if (!ensureCapacity(count_ + 2U)) {
            outErrno = kErrNomemPositive;
            return -1;
        }
        entries_[count_] = entry;
        owned_[count_]   = false;
        ++count_;
        entries_[count_] = nullptr;
        return 0;
    }

    /// @brief Remove all environment entries and keep a valid null-terminated empty array.
    /// @return Zero on success, or `-1` on allocation failure.
    int clear() noexcept
    {
        initialized_ = true;
        for (size_t i = 0U; i < count_; ++i) {
            if (owned_[i])
                alloc_.deallocate(entries_[i]);
            entries_[i] = nullptr;
            owned_[i]   = false;
        }
        count_ = 0U;
        if (!ensureCapacity(2U))
            return -1;
        entries_[0] = nullptr;
        return 0;
    }

    /// @brief Return the null-terminated `environ` vector pointer.
    /// @return Array pointer, never null once initialised.
    // misra-cpp23-exempt: MISRA-M23-019 (constexpr-cpp23) - returns mutable pointer to internal storage
    char** data() noexcept
    {
        return entries_;
    }

private:
    /// @brief Locate the zero-based index of `name`, or return `count_`.
    /// @param name Environment variable name without `=`.
    /// @return Matching slot index, or `count_` when absent.
    size_t findIndex(const char* name) const noexcept
    {
        const size_t nlen = strLen(name);
        for (size_t i = 0U; i < count_; ++i) {
            if ((entries_[i] != nullptr) && (strNcmp(entries_[i], name, nlen) == 0) && (entries_[i][nlen] == '='))
                return i;
        }
        return count_;
    }

    /// @brief Grow `entries_` and `owned_` to hold at least `needed` slots.
    /// @param needed Minimum slot capacity required.
    /// @return True when capacity meets `needed`.
    bool ensureCapacity(size_t needed) noexcept
    {
        if (needed <= cap_)
            return true;
        const size_t newCap = cap_ == 0U ? 16U : (cap_ * 2U < needed ? needed : cap_ * 2U);
        auto* nextEntries   = static_cast<char**>(alloc_.allocate(newCap * sizeof(char*)));
        auto* nextOwned     = static_cast<bool*>(alloc_.allocate(newCap * sizeof(bool)));
        if ((nextEntries == nullptr) || (nextOwned == nullptr)) {
            if (nextEntries != nullptr)
                alloc_.deallocate(nextEntries);
            if (nextOwned != nullptr)
                alloc_.deallocate(nextOwned);
            return false;
        }
        for (size_t i = 0U; i < count_; ++i) {
            nextEntries[i] = entries_[i];
            nextOwned[i]   = owned_[i];
        }
        nextEntries[count_] = nullptr;
        if (entries_ != nullptr)
            alloc_.deallocate(entries_);
        if (owned_ != nullptr)
            alloc_.deallocate(owned_);
        entries_ = nextEntries;
        owned_   = nextOwned;
        cap_     = newCap;
        return true;
    }

    /// @brief Allocator backend for table vectors and copied strings.
    Alloc& alloc_;
    /// @brief Null-terminated vector of `NAME=VALUE` entries.
    char** entries_ { nullptr };
    /// @brief Ownership flags matching `entries_`.
    bool* owned_ { nullptr };
    /// @brief Active entry count excluding the trailing null sentinel.
    size_t count_ { 0U };
    /// @brief Allocated slot capacity of `entries_` and `owned_`.
    size_t cap_ { 0U };
    /// @brief True once `importInitial` or `clear` initialised the table.
    bool initialized_ { false };
};

/// @brief Compute `nmemb * size` without unsigned overflow.
/// @param nmemb Element count.
/// @param size Byte size per element.
/// @param out Output receiving the product when valid.
/// @return True on success, or false when multiplication overflows `size_t`.
/// @satisfies POSIX-2024-C17-002-09
constexpr bool checkedMulSize(size_t nmemb, size_t size, size_t& out) noexcept
{
    if ((size != 0U) && (nmemb > SIZE_MAX / size))
        return false;
    out = nmemb * size;
    return true;
}

/// @brief Re-entrant in-place sort passing caller context `arg` to `compar`.
/// @param base Pointer to contiguous array storage.
/// @param nmemb Element count.
/// @param size Byte size of each element.
/// @param compar Comparison callback returning negative, zero, or positive.
/// @param arg Opaque caller context pointer forwarded to `compar`.
/// @satisfies POSIX-2024-C17-002-09
// misra-cpp23-exempt: MISRA-M23-020 (constexpr-cpp23) - mutates base through pointer, reference, or compound operator
inline void quickSortWithArg(void* base, size_t nmemb, size_t size, CompareArgFn compar, void* arg) noexcept
{
    if ((base == nullptr) || (compar == nullptr) || (nmemb < 2U) || (size == 0U))
        return;
    auto* bytes   = static_cast<uint8_t*>(base);
    auto swapElem = [size](uint8_t* a, uint8_t* b) noexcept {
        if (a == b)
            return;
        for (size_t i = 0U; i < size; ++i) {
            const uint8_t tmp = a[i];
            a[i]              = b[i];
            b[i]              = tmp;
        }
    };
    for (size_t i = 1U; i < nmemb; ++i) {
        size_t j = i;
        while ((j > 0U) && (compar(bytes + (j - 1U) * size, bytes + j * size, arg) > 0)) {
            swapElem(bytes + (j - 1U) * size, bytes + j * size);
            --j;
        }
    }
}

} // namespace victorios::libc
