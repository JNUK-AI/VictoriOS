#include <stddef.h>
#include <stdint.h>

/// @cond user_builtins
/// @brief Copy count bytes from src to dst in freestanding Ring-3 binaries.
/// @param dst Destination memory buffer.
/// @param src Source memory buffer.
/// @param count Number of bytes to copy.
/// @return Pointer to dst.
extern "C" void* memcpy(void* dst, const void* src, size_t count)
{
    auto* d = static_cast<uint8_t*>(dst);
    const auto* s = static_cast<const uint8_t*>(src);
    for (size_t i = 0U; i < count; ++i)
        d[i] = s[i];
    return dst;
}

/// @brief Fill a Ring-3 memory buffer with a constant byte value.
/// @param dst Destination memory buffer.
/// @param value Byte value written across dst.
/// @param count Number of bytes to fill.
/// @return Pointer to dst.
extern "C" void* memset(void* dst, int value, size_t count)
{
    auto* d = static_cast<uint8_t*>(dst);
    const uint8_t byte = static_cast<uint8_t>(value);
    for (size_t i = 0U; i < count; ++i)
        d[i] = byte;
    return dst;
}
/// @endcond
