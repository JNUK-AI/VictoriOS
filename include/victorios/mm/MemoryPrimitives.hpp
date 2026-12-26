#pragma once

#include <stddef.h>
#include <stdint.h>

/// @brief Memory management primitives, page tables, and freestanding byte operations.
namespace victorios::mm {

/// @brief Copy `count` non-overlapping bytes from `src` to `dst`.
/// @satisfies `VICTORIOS-SEC-MEM-001-03`
/// @param dst Destination byte buffer.
/// @param src Source byte buffer.
/// @param count Number of bytes to copy.
/// @return Original `dst` pointer.
constexpr void* memCopyBytes(void* dst, const void* src, size_t count) noexcept
{
    if ((dst == nullptr) || (src == nullptr) || (count == 0U))
        return dst;
    auto* d       = static_cast<uint8_t*>(dst);
    const auto* s = static_cast<const uint8_t*>(src);
    for (size_t i = 0U; i < count; ++i)
        d[i] = s[i];
    return dst;
}

/// @brief Copy `count` bytes from `src` to `dst` safely when ranges overlap.
/// @satisfies `VICTORIOS-SEC-MEM-001-03`
/// @param dst Destination byte buffer.
/// @param src Source byte buffer.
/// @param count Number of bytes to move.
/// @return Original `dst` pointer.
inline void* memMoveBytes(void* dst, const void* src, size_t count) noexcept
{
    if ((dst == nullptr) || (src == nullptr) || (count == 0U) || (dst == src))
        return dst;
    auto* d            = static_cast<uint8_t*>(dst);
    const auto* s      = static_cast<const uint8_t*>(src);
    const uintptr_t da = __builtin_bit_cast(uintptr_t, d);
    const uintptr_t sa = __builtin_bit_cast(uintptr_t, s);
    if ((da > sa) && ((da - sa) < count)) {
        for (size_t i = count; i > 0U; --i)
            d[i - 1U] = s[i - 1U];
        return dst;
    }
    for (size_t i = 0U; i < count; ++i)
        d[i] = s[i];
    return dst;
}

/// @brief Fill `count` bytes starting at `dst` with `static_cast<uint8_t>(value)`.
/// @satisfies `VICTORIOS-SEC-MEM-001-03`
/// @param dst Destination byte buffer.
/// @param value Fill value truncated to unsigned 8-bit byte.
/// @param count Number of bytes to write.
/// @return Original `dst` pointer.
constexpr void* memSetBytes(void* dst, int value, size_t count) noexcept
{
    if ((dst == nullptr) || (count == 0U))
        return dst;
    auto* d            = static_cast<uint8_t*>(dst);
    const uint8_t fill = static_cast<uint8_t>(value);
    for (size_t i = 0U; i < count; ++i)
        d[i] = fill;
    return dst;
}

/// @brief Compare `count` bytes lexicographically as unsigned 8-bit values.
/// @satisfies `VICTORIOS-SEC-MEM-001-03`
/// @param lhs First byte buffer.
/// @param rhs Second byte buffer.
/// @param count Maximum number of bytes to compare.
/// @return Negative, zero, or positive integer matching standard `memcmp` sign.
constexpr int memCmpBytes(const void* lhs, const void* rhs, size_t count) noexcept
{
    if ((lhs == nullptr) || (rhs == nullptr) || (count == 0U))
        return 0;
    const auto* a = static_cast<const uint8_t*>(lhs);
    const auto* b = static_cast<const uint8_t*>(rhs);
    for (size_t i = 0U; i < count; ++i) {
        if (a[i] != b[i])
            return (a[i] < b[i]) ? -1 : 1;
    }
    return 0;
}

} // namespace victorios::mm
