#include "../../libc/include/stdalign.h"
#include "../../libc/include/stdnoreturn.h"

#include <wchar.h>

extern "C" size_t mbrtowc(wchar_t* pwc, const char* s, size_t n, mbstate_t* ps);

#include "victorios/libc/PrintfScanf.hpp"
#include "victorios/libc/StdioCore.hpp"

#include <assert.h>
#include <stdarg.h>
#include <stdint.h>

static_assert(__alignas_is_defined == 1, "stdalign.h must define __alignas_is_defined");
static_assert(__alignof_is_defined == 1, "stdalign.h must define __alignof_is_defined");
static_assert(sizeof(char16_t) == 2U, "char16_t must be 16 bits");
static_assert(sizeof(char32_t) == 4U, "char32_t must be 32 bits");

extern "C" uint64_t __VERIFIER_nondet_ulong(void);

namespace {

struct NullIoBackend {
    int64_t readFd(int, void*, size_t, int&) noexcept { return 0LL; }
    int64_t writeFd(int, const void*, size_t n, int&) noexcept { return static_cast<int64_t>(n); }
    int64_t seekFd(int, int64_t off, int, int&) noexcept { return off; }
    int closeFd(int, int&) noexcept { return 0; }
};

int scanTwoMc(const char* input, bool allowAlloc, uint8_t* scratch, size_t scratchLen,
    char** outPtr) noexcept
{
    size_t idx = 0U;
    auto getcFn = [&]() noexcept -> int {
        return input[idx] == '\0' ? -1 : static_cast<unsigned char>(input[idx++]);
    };
    auto ungetcFn = [&](int ch) noexcept {
        if (ch >= 0 && idx > 0U)
            --idx;
    };
    auto allocFn = [&](size_t n) noexcept -> void* {
        return (allowAlloc && n <= scratchLen) ? scratch : nullptr;
    };
    auto freeFn = [&](void*) noexcept { };
    auto callHelper = [&](const char* fmt, ...) noexcept -> int {
        va_list ap;
        va_start(ap, fmt);
        const int rc = victorios::libc::parseScanf(
            victorios::libc::makeScanfIo(getcFn, ungetcFn, allocFn, freeFn), fmt, ap);
        va_end(ap);
        return rc;
    };
    return callHelper("%2mc", outPtr);
}

} // namespace

int main()
{
    assert(__alignas_is_defined == 1);
    assert(__alignof_is_defined == 1);
    assert(sizeof(char16_t) == 2U);
    assert(sizeof(char32_t) == 4U);
    const uint64_t symVal = __VERIFIER_nondet_ulong();
    assert((static_cast<char16_t>(symVal) & 0xFFFFU) == static_cast<char16_t>(symVal));

    // StreamOps::memWrite rejects overflow counts without out-of-bounds writes.
    NullIoBackend io;
    victorios::libc::StreamOps<NullIoBackend> ops(io);
    uint8_t backing[4] { };
    victorios::libc::FileStream stream { };
    stream.mem = backing;
    stream.memCap = sizeof(backing);
    stream.memPos = 2LL;
    stream.writable = true;
    const uint8_t src[4] { 1U, 2U, 3U, 4U };
    int outErr = 0;
    assert(ops.writeBytes(&stream, src, static_cast<size_t>(INT64_MAX), outErr) == 0U);
    assert(outErr == 75 && stream.error && stream.memPos == 2LL);

    // parseScanf %2mc fails closed on allocation failure.
    uint8_t scratch[8] { };
    char* outBuf = nullptr;
    const int oomRc = scanTwoMc("ab", false, scratch, sizeof(scratch), &outBuf);
    assert(oomRc == -1 && outBuf == nullptr);
    const int okRc = scanTwoMc("xy", true, scratch, sizeof(scratch), &outBuf);
    assert(okRc == 1 && outBuf != nullptr && outBuf[0] == 'x' && outBuf[1] == 'y');

#ifdef VICTORIOS_BMC_VACUITY_PROBE
#if defined(CPROVER)
    __CPROVER_assert(0, "VANGUARD_VACUITY_PROBE");
#else
    __ESBMC_assert(0, "VANGUARD_VACUITY_PROBE");
#endif
#endif
    return 0;
}
