#pragma once

#include <stddef.h>
#include <stdint.h>

namespace victorios::mm {

/// @brief Byte size of an `x86_64` `FXSAVE` / `FXRSTOR` floating-point save area.
inline constexpr size_t kFxsaveSize = 512U;

/// @brief Default `x87` Floating-Point Control Word (`FCW`) with all exceptions masked.
inline constexpr uint16_t kDefaultFcw = 0x037FU;

/// @brief Default `SSE` control and status register (`MXCSR`) with all exceptions masked.
inline constexpr uint32_t kDefaultMxcsr = 0x1F80U;

/// @brief Byte offset of `FCW` inside a 512-byte `FXSAVE` state buffer.
inline constexpr size_t kFxsaveFcwOffset = 0U;

/// @brief Byte offset of `MXCSR` inside a 512-byte `FXSAVE` state buffer.
inline constexpr size_t kFxsaveMxcsrOffset = 24U;

/// @brief Clear a memory range to zero using volatile stores to prevent elision.
/// @param ptr Destination buffer pointer, ignored when null.
/// @param len Number of bytes to overwrite with zero.
/// @satisfies VICTORIOS-SEC-MEM-003-01
// misra-cpp23-exempt: MISRA-M23-020 (constexpr-cpp23) - mutates ptr through volatile pointer
inline void zeroizeBytes(void* ptr, size_t len) noexcept
{
    if ((ptr == nullptr) || (len == 0U))
        return;
    volatile uint8_t* dst = static_cast<volatile uint8_t*>(ptr);
    for (size_t i = 0U; i < len; ++i)
        dst[i] = 0U;
}

/// @brief Clear one 4 kB memory page to zero before reuse.
/// @param page Pointer to the 4096-byte page buffer, ignored when null.
/// @satisfies VICTORIOS-SEC-MEM-003-01
inline void zeroizePage4K(void* page) noexcept
{
    if (page == nullptr)
        return;
    if ((__builtin_bit_cast(uintptr_t, page) & 7U) == 0U) {
        volatile uint64_t* words = static_cast<volatile uint64_t*>(page);
        for (size_t i = 0U; i < 512U; ++i)
            words[i] = 0ULL;
        return;
    }
    zeroizeBytes(page, 4096U);
}

/// @brief Clear a 512-byte `FXSAVE` buffer and initialise default `FCW` and `MXCSR`.
/// @param fxState Reference to a 512-byte `FXSAVE` state array.
/// @satisfies VICTORIOS-SEC-MEM-003-01
inline void zeroizeFxState(uint8_t (&fxState)[kFxsaveSize]) noexcept
{
    zeroizeBytes(fxState, kFxsaveSize);
    fxState[kFxsaveFcwOffset]        = static_cast<uint8_t>(kDefaultFcw & 0xFFU);
    fxState[kFxsaveFcwOffset + 1U]   = static_cast<uint8_t>((static_cast<unsigned int>(kDefaultFcw) >> 8U) & 0xFFU);
    fxState[kFxsaveMxcsrOffset]      = static_cast<uint8_t>(kDefaultMxcsr & 0xFFU);
    fxState[kFxsaveMxcsrOffset + 1U] = static_cast<uint8_t>((kDefaultMxcsr >> 8U) & 0xFFU);
    fxState[kFxsaveMxcsrOffset + 2U] = static_cast<uint8_t>((kDefaultMxcsr >> 16U) & 0xFFU);
    fxState[kFxsaveMxcsrOffset + 3U] = static_cast<uint8_t>((kDefaultMxcsr >> 24U) & 0xFFU);
}

} // namespace victorios::mm
