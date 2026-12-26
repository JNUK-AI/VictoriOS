// @esbmc-no-irep2-adjust
// @esbmc-extra-flags: --no-library -ffreestanding -Ilibc/include
#undef _GNU_SOURCE
#undef _DEFAULT_SOURCE
#define _POSIX_C_SOURCE 202405L
#include <assert.h>
#include <complex.h>
#include <ctype.h>
#include <errno.h>
#include <fenv.h>
#include <inttypes.h>
#include <limits.h>
#include <locale.h>
#include <math.h>
#include <setjmp.h>
#include <signal.h>
#include <stdalign.h>
#include <stdarg.h>
#include <stdatomic.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <stdnoreturn.h>
#include <string.h>
#include <tgmath.h>
#include <threads.h>
#include <time.h>
#include <uchar.h>
#include <wchar.h>
#include <wctype.h>
#include <wordexp.h>

#include "victorios/libc/PrintfScanf.hpp"
#include "victorios/libc/StdioCore.hpp"

static_assert(__alignas_is_defined == 1, "stdalign.h must define __alignas_is_defined");
static_assert(__alignof_is_defined == 1, "stdalign.h must define __alignof_is_defined");
static_assert(sizeof(char16_t) == 2U, "char16_t must be 16 bits");
static_assert(sizeof(char32_t) == 4U, "char32_t must be 32 bits");

extern "C" uint64_t __VERIFIER_nondet_ulong(void);
extern "C" void __ESBMC_assert(bool, const char*);

namespace {

[[noreturn]] void unusedNoreturnHelper() noexcept
{
    abort();
}

struct NullIoBackend {
    int64_t readFd(int, void*, size_t, int&) noexcept
    {
        return 0LL;
    }
    int64_t writeFd(int, const void*, size_t n, int&) noexcept
    {
        return static_cast<int64_t>(n);
    }
    int64_t seekFd(int, int64_t off, int, int&) noexcept
    {
        return off;
    }
    int closeFd(int, int&) noexcept
    {
        return 0;
    }
};

int scanTwoMc(const char* input, bool allowAlloc, uint8_t* scratch, size_t scratchLen, char** outPtr) noexcept
{
    size_t idx  = 0U;
    auto getcFn = [&]() noexcept -> int { return input[idx] == '\0' ? -1 : static_cast<unsigned char>(input[idx++]); };
    auto ungetcFn = [&](int ch) noexcept {
        if (ch >= 0 && idx > 0U)
            --idx;
    };
    auto allocFn    = [&](size_t n) noexcept -> void* { return (allowAlloc && n <= scratchLen) ? scratch : nullptr; };
    auto freeFn     = [&](void*) noexcept {};
    auto callHelper = [&](const char* fmt, ...) noexcept -> int {
        va_list ap;
        va_start(ap, fmt);
        const int rc
            = victorios::libc::parseScanf(victorios::libc::makeScanfIo(getcFn, ungetcFn, allocFn, freeFn), fmt, ap);
        va_end(ap);
        return rc;
    };
    return callHelper("%2mc", outPtr);
}

} // namespace

/// @brief Bounded model checking entry point for ISO C17/C23 libc headers and StdioCore.
/// @return Zero when every assertion holds.
int main()
{
    (void)&unusedNoreturnHelper;
    // Reference at least one symbol from each of the 24 C17/POSIX headers.
    __ESBMC_assert(sizeof(&abort) > 0U, "assert.h abort");
    __ESBMC_assert(sizeof(&cabsf) > 0U, "complex.h cabsf");
    __ESBMC_assert(sizeof(&isdigit) > 0U, "ctype.h isdigit");
    __ESBMC_assert(E2BIG == 7 && EMSGSIZE == 90, "errno.h ABI codes");
    __ESBMC_assert(FE_TONEAREST >= 0, "fenv.h FE_TONEAREST");
    __ESBMC_assert(sizeof(PRIX64) > 1U, "inttypes.h PRIX64");
    __ESBMC_assert(CHAR_BIT == 8, "limits.h CHAR_BIT");
    __ESBMC_assert(LC_ALL >= 0, "locale.h LC_ALL");
    __ESBMC_assert(FP_ZERO != FP_NAN, "math.h FP classes");
    __ESBMC_assert(sizeof(&longjmp) > 0U, "setjmp.h longjmp");
    __ESBMC_assert(CLD_EXITED != 0, "signal.h CLD_EXITED");
    __ESBMC_assert(__alignas_is_defined == 1 && __alignof_is_defined == 1, "stdalign.h");
    const atomic_flag flag = ATOMIC_FLAG_INIT;
    (void)flag;
    __ESBMC_assert(BUFSIZ > 0 && EOF < 0, "stdio.h BUFSIZ/EOF");
    __ESBMC_assert(EXIT_SUCCESS == 0 && EXIT_FAILURE != 0, "stdlib.h exit codes");
    __ESBMC_assert(sizeof(&memcpy) > 0U, "string.h memcpy");
    __ESBMC_assert(sizeof(&acos) > 0U, "tgmath.h acos");
    const once_flag once = ONCE_FLAG_INIT;
    (void)once;
    __ESBMC_assert(CLOCK_REALTIME != CLOCK_MONOTONIC, "time.h clocks");
    __ESBMC_assert(sizeof(&mbrtoc16) > 0U, "uchar.h mbrtoc16");
    __ESBMC_assert(WCHAR_MAX > WCHAR_MIN, "wchar.h range");
    __ESBMC_assert(sizeof(&iswalpha) > 0U, "wctype.h iswalpha");
    __ESBMC_assert(WRDE_NOSPACE == 1, "wordexp.h WRDE_NOSPACE");

    const uint64_t symVal = __VERIFIER_nondet_ulong();
    __ESBMC_assert((static_cast<char16_t>(symVal) & 0xFFFFU) == static_cast<char16_t>(symVal), "char16_t width");

    // StreamOps::writeBytes rejects overflow counts without out-of-bounds writes.
    NullIoBackend io;
    victorios::libc::StreamOps<NullIoBackend> ops(io);
    uint8_t backing[4] {};
    victorios::libc::FileStream stream {};
    stream.mem      = backing;
    stream.memCap   = sizeof(backing);
    stream.memPos   = 2LL;
    stream.writable = true;
    const uint8_t src[4] { 1U, 2U, 3U, 4U };
    int outErr = 0;
    __ESBMC_assert(
        ops.writeBytes(&stream, src, static_cast<size_t>(INT64_MAX), outErr) == 0U, "overflow write rejected");
    __ESBMC_assert(outErr == 75 && stream.error && stream.memPos == 2LL, "EOVERFLOW recorded");

    // parseScanf %2mc fails closed on allocation failure.
    uint8_t scratch[8] {};
    char* outBuf    = nullptr;
    const int oomRc = scanTwoMc("ab", false, scratch, sizeof(scratch), &outBuf);
    __ESBMC_assert(oomRc == -1 && outBuf == nullptr, "scanf OOM fail closed");
    const int okRc = scanTwoMc("xy", true, scratch, sizeof(scratch), &outBuf);
    __ESBMC_assert(okRc == 1 && outBuf != nullptr && outBuf[0] == 'x' && outBuf[1] == 'y', "scanf %2mc exact");

    // FormatSpec wire/parser descriptors stay non-empty.
    static_assert(sizeof(victorios::libc::detail::PrintfSpec) > 0U);
    static_assert(sizeof(victorios::libc::detail::ScanfSpec) > 0U);

#ifdef VICTORIOS_BMC_VACUITY_PROBE
#if defined(CPROVER)
    __CPROVER_assert(0, "VANGUARD_VACUITY_PROBE");
#else
    __ESBMC_assert(0, "VANGUARD_VACUITY_PROBE");
#endif
#endif
    return 0;
}
