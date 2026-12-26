#include "victorios/mm/MemoryPrimitives.hpp"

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
    auto* d            = static_cast<uint8_t*>(dst);
    const auto* s      = static_cast<const uint8_t*>(src);
    uint64_t qwords    = count >> 3U;
    const uint64_t rem = count & 7U;
    asm volatile("cld\n\t"
                 "rep movsq\n\t"
                 "mov %[rem], %%rcx\n\t"
                 "rep movsb"
        : "+D"(d), "+S"(s), "+c"(qwords)
        : [rem] "r"(rem)
        : "memory");
    return dst;
}

/// @brief Copy bytes between potentially overlapping buffers in freestanding Ring-3 binaries.
/// @param dst Destination memory buffer.
/// @param src Source memory buffer.
/// @param count Number of bytes to copy.
/// @return Pointer to dst.
extern "C" void* memmove(void* dst, const void* src, size_t count)
{
    return victorios::mm::memMoveBytes(dst, src, count);
}

/// @brief Fill a Ring-3 memory buffer with a constant byte value.
/// @param dst Destination memory buffer.
/// @param value Byte value written across dst.
/// @param count Number of bytes to fill.
/// @return Pointer to dst.
extern "C" void* memset(void* dst, int value, size_t count)
{
    auto* d             = static_cast<uint8_t*>(dst);
    const uint64_t byte = static_cast<uint64_t>(static_cast<uint8_t>(value));
    const uint64_t fill = byte * 0x0101010101010101ULL;
    uint64_t qwords     = count >> 3U;
    const uint64_t rem  = count & 7U;
    asm volatile("cld\n\t"
                 "rep stosq\n\t"
                 "mov %[rem], %%rcx\n\t"
                 "rep stosb"
        : "+D"(d), "+c"(qwords)
        : "a"(fill), [rem] "r"(rem)
        : "memory");
    return dst;
}
/// @brief Compare two memory buffers as unsigned bytes in freestanding Ring-3 binaries.
/// @param lhs First memory buffer.
/// @param rhs Second memory buffer.
/// @param count Maximum byte count to compare.
/// @return Negative, zero, or positive integer matching standard `memcmp` ordering.
extern "C" int memcmp(const void* lhs, const void* rhs, size_t count)
{
    return victorios::mm::memCmpBytes(lhs, rhs, count);
}
/// @endcond
