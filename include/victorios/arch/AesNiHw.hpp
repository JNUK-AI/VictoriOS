#pragma once

#include <stddef.h>
#include <stdint.h>

/// @brief Architecture-specific hardware instruction wrappers isolated in the Trusted Computing Base (TCB).
namespace victorios::arch {

/// @brief Isolated `x86_64` `CPUID`, `AES`-`NI`, and `PCLMULQDQ` hardware primitive wrapper.
/// @satisfies VICTORIOS-TCB-004
struct AesNiHw {
    /// @brief Byte size of an expanded `AES`-256 round-key schedule (15 x 16 bytes).
    static constexpr size_t kAes256RoundKeyBytes = 240U;
    /// @brief Byte size of one `AES` block.
    static constexpr size_t kAesBlockBytes = 16U;

    /// @brief Query whether the host processor advertises both `AES`-`NI` and `PCLMULQDQ`.
    /// @return True when hardware `AES`-`NI` and `PCLMULQDQ` instructions are available.
    static bool hasAesNiAndPclmul() noexcept
    {
#if defined(__x86_64__) && defined(__SSE2__) && !defined(__ESBMC__) && !defined(CPROVER)
        uint32_t eax = 1U;
        uint32_t ebx = 0U;
        uint32_t ecx = 0U;
        uint32_t edx = 0U;
        asm volatile("cpuid" : "+a"(eax), "=b"(ebx), "=c"(ecx), "=d"(edx) : : "cc");
        const bool hasAes    = (ecx & (1U << 25U)) != 0U;
        const bool hasPclmul = (ecx & (1U << 1U)) != 0U;
        return hasAes && hasPclmul;
#else
        return false;
#endif
    }

    /// @brief Encrypt one 16-byte `AES`-256 block using `AES`-`NI` when hardware support exists.
    /// @param roundKeys Expanded 240-byte `AES`-256 round-key schedule.
    /// @param in Plaintext 16-byte input block.
    /// @param out Ciphertext 16-byte output block.
    /// @return True if hardware encryption ran, or false if the caller must use software fallback.
    static bool encryptBlockHw(const uint8_t roundKeys[kAes256RoundKeyBytes], const uint8_t in[kAesBlockBytes],
        uint8_t out[kAesBlockBytes]) noexcept
    {
        if ((roundKeys == nullptr) || (in == nullptr) || (out == nullptr) || !hasAesNiAndPclmul())
            return false;
#if defined(__x86_64__) && defined(__SSE2__) && !defined(__ESBMC__) && !defined(CPROVER)
        // Use explicit AES-NI byte encodings via asm so default non-AES-NI builds compile cleanly.
        asm volatile("movdqu (%1), %%xmm0\n\t"
                     "movdqu 0(%0), %%xmm1\n\t"
                     "pxor %%xmm1, %%xmm0\n\t"
                     "movdqu 16(%0), %%xmm1\n\t"
                     "aesenc %%xmm1, %%xmm0\n\t"
                     "movdqu 32(%0), %%xmm1\n\t"
                     "aesenc %%xmm1, %%xmm0\n\t"
                     "movdqu 48(%0), %%xmm1\n\t"
                     "aesenc %%xmm1, %%xmm0\n\t"
                     "movdqu 64(%0), %%xmm1\n\t"
                     "aesenc %%xmm1, %%xmm0\n\t"
                     "movdqu 80(%0), %%xmm1\n\t"
                     "aesenc %%xmm1, %%xmm0\n\t"
                     "movdqu 96(%0), %%xmm1\n\t"
                     "aesenc %%xmm1, %%xmm0\n\t"
                     "movdqu 112(%0), %%xmm1\n\t"
                     "aesenc %%xmm1, %%xmm0\n\t"
                     "movdqu 128(%0), %%xmm1\n\t"
                     "aesenc %%xmm1, %%xmm0\n\t"
                     "movdqu 144(%0), %%xmm1\n\t"
                     "aesenc %%xmm1, %%xmm0\n\t"
                     "movdqu 160(%0), %%xmm1\n\t"
                     "aesenc %%xmm1, %%xmm0\n\t"
                     "movdqu 176(%0), %%xmm1\n\t"
                     "aesenc %%xmm1, %%xmm0\n\t"
                     "movdqu 192(%0), %%xmm1\n\t"
                     "aesenc %%xmm1, %%xmm0\n\t"
                     "movdqu 208(%0), %%xmm1\n\t"
                     "aesenc %%xmm1, %%xmm0\n\t"
                     "movdqu 224(%0), %%xmm1\n\t"
                     "aesenclast %%xmm1, %%xmm0\n\t"
                     "movdqu %%xmm0, (%2)\n\t"
                     "pxor %%xmm0, %%xmm0\n\t"
                     "pxor %%xmm1, %%xmm1\n\t"
            :
            : "r"(roundKeys), "r"(in), "r"(out)
            : "xmm0", "xmm1", "memory");
        return true;
#else
        return false;
#endif
    }
};

} // namespace victorios::arch
