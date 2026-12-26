#pragma once

#include "victorios/libc/FormatSpec.hpp"
#include "victorios/libc/StdlibOps.hpp"
#include "victorios/libc/StringOps.hpp"

#include <stdarg.h> // misra-cpp23-exempt: MISRA-M23-012 (std-byteswap-unreachable) - POSIX C ABI
#include <stddef.h>
#include <stdint.h>
#include <wchar.h>

/// @brief Freestanding `scanf` parsing engine and field scanners.
namespace victorios::libc {

/// @brief Bundled input and `%m` heap callbacks for `parseScanf`.
/// @tparam GetFn Callable returning next `int` byte or `-1` on end of stream.
/// @tparam UngetFn Callable accepting one `int` byte to push back.
/// @tparam AllocFn Callable allocating `size_t` bytes for `%m` outputs.
/// @tparam FreeFn Callable releasing a pointer previously returned by `alloc`.
/// @satisfies POSIX-2024-STR-001-21
template <typename GetFn, typename UngetFn, typename AllocFn, typename FreeFn> struct ScanfIo {
    /// @brief Input byte callback.
    GetFn getc;
    /// @brief Pushback byte callback.
    UngetFn ungetc;
    /// @brief Heap allocator callback for `%m`.
    AllocFn alloc;
    /// @brief Heap deallocator callback for `%m` growth and failure cleanup.
    FreeFn freeFn;
};

/// @brief Construct a `ScanfIo` bundle with deduced callback types.
/// @tparam GetFn Callable returning next `int` byte or `-1`.
/// @tparam UngetFn Callable pushing back one `int` byte.
/// @tparam AllocFn Callable allocating `size_t` bytes.
/// @tparam FreeFn Callable releasing allocated pointers.
/// @param getc Input byte callback.
/// @param ungetc Pushback byte callback.
/// @param alloc Heap allocator callback.
/// @param freeFn Heap deallocator callback.
/// @return Populated `ScanfIo` bundle.
/// @satisfies POSIX-2024-STR-001-21
template <typename GetFn, typename UngetFn, typename AllocFn, typename FreeFn>
constexpr ScanfIo<GetFn, UngetFn, AllocFn, FreeFn> makeScanfIo(
    GetFn getc, UngetFn ungetc, AllocFn alloc, FreeFn freeFn) noexcept
{
    return ScanfIo<GetFn, UngetFn, AllocFn, FreeFn> { getc, ungetc, alloc, freeFn };
}

/// @brief Internal `scanf` parser state and conversion engine.
namespace detail {

/// @brief Stateful reader driving `parseScanf` conversions.
/// @tparam Io `ScanfIo` callback bundle type.
/// @satisfies POSIX-2024-STR-001-21
template <typename Io> class ScanfEngine {
public:
    /// @brief Construct a `ScanfEngine` over `io`.
    /// @param io Input and heap callback bundle.
    explicit ScanfEngine(Io& io) noexcept
        : io_(io)
    {
    }

    /// @brief Return count of assigned conversions so far.
    /// @return Assigned item count.
    int assigned() const noexcept
    {
        return assigned_;
    }

    /// @brief Execute `scanf` format string `fmt` into `args`.
    /// @param fmt Null-terminated format string.
    /// @param args Active variadic destination list.
    /// @return Assigned count or `-1` on early input failure.
    // misra-cpp23-exempt: MISRA-M23-019 (constexpr-cpp23) - mutates state via member call, reference, or local pointer
    int run(const char* fmt, VarArgs& args) noexcept
    {
        while (*fmt != '\0') {
            if ((isSpace(static_cast<uint8_t>(*fmt)) != 0)) {
                while ((isSpace(static_cast<uint8_t>(*fmt)) != 0))
                    ++fmt;
                skipInputSpace();
                continue;
            }
            if (*fmt != '%') {
                const ScanfStatus st = matchLiteral(*fmt++);
                if (st != ScanfStatus::Continue)
                    return finishStatus(st);
                continue;
            }
            ++fmt;
            if (*fmt == '%') {
                ++fmt;
                const ScanfStatus st = matchLiteral('%');
                if (st != ScanfStatus::Continue)
                    return finishStatus(st);
                continue;
            }
            ScanfSpec sp {};
            if (!parseScanfSpec(fmt, sp))
                break;
            const ScanfStatus st = dispatchSpec(fmt, sp, args);
            if (st != ScanfStatus::Continue)
                return finishStatus(st);
        }
        return assigned_;
    }

private:
    /// @brief Mutable destination state for `%s` and `%[...]` scanning.
    /// @satisfies POSIX-2024-STR-001-21
    struct StringSink {
        /// @brief Caller buffer for non-`%m` output.
        char* dst { nullptr };
        /// @brief Caller pointer slot for `%m` output.
        char** mDst { nullptr };
        /// @brief Heap buffer for `%m` output.
        char* dynBuf { nullptr };
        /// @brief Allocated capacity of `dynBuf`.
        size_t cap { 32U };
        /// @brief Bytes written so far.
        size_t len { 0U };
    };

    /// @brief Read one byte and increment `consumed_`.
    /// @return Byte value `0..255`, or `-1` on EOF.
    int nextCh() noexcept
    {
        const int c = io_.getc();
        if (c >= 0)
            ++consumed_;
        return c;
    }

    /// @brief Push back one byte and decrement `consumed_`.
    /// @param c Byte value, or `-1` (no-op).
    void pushCh(int c) noexcept
    {
        if (c >= 0) {
            io_.ungetc(c);
            if (consumed_ > 0U)
                --consumed_;
        }
    }

    /// @brief Skip consecutive whitespace bytes from the input stream.
    // misra-cpp23-exempt: MISRA-M23-019 (constexpr-cpp23) - mutates state via member call, reference, or local pointer
    void skipInputSpace() noexcept
    {
        int c = nextCh();
        while ((c >= 0) && (isSpace(c) != 0))
            c = nextCh();
        pushCh(c);
    }

    /// @brief Convert a terminal `ScanfStatus` into the POSIX `scanf` return value.
    /// @param st Terminal status.
    /// @return Assigned item count or `-1`.
    int finishStatus(ScanfStatus st) const noexcept
    {
        return ((st == ScanfStatus::StopEof) && (assigned_ == 0)) ? -1 : assigned_;
    }

    /// @brief Match a single literal byte `expected` from the input stream.
    /// @param expected Expected character.
    /// @return `Continue`, `StopMatch`, or `StopEof`.
    // misra-cpp23-exempt: MISRA-M23-019 (constexpr-cpp23) - mutates state via member call, reference, or local pointer
    ScanfStatus matchLiteral(char expected) noexcept
    {
        const int c = nextCh();
        if (c < 0)
            return ScanfStatus::StopEof;
        if (c != static_cast<uint8_t>(expected)) {
            pushCh(c);
            return ScanfStatus::StopMatch;
        }
        return ScanfStatus::Continue;
    }

    /// @brief Append one character into `sink`, growing `dynBuf` when needed.
    /// @param sink Active string sink.
    /// @param ch Byte to append.
    /// @return True on success, or false on allocation failure.
    // misra-cpp23-exempt: MISRA-M23-019 (constexpr-cpp23) - mutates state via member call, reference, or local pointer
    bool appendSinkChar(StringSink& sink, char ch) noexcept
    {
        if (sink.dst != nullptr) {
            sink.dst[sink.len++] = ch;
            return true;
        }
        if ((sink.mDst == nullptr) || (sink.dynBuf == nullptr)) {
            ++sink.len;
            return true;
        }
        if (sink.len + 2U >= sink.cap) {
            if (sink.cap > (static_cast<size_t>(-1) / 2U))
                return false;
            const size_t nextCap = sink.cap * 2U;
            auto* grown          = static_cast<char*>(io_.alloc(nextCap));
            if (grown == nullptr)
                return false;
            // misra-cpp23-exempt: MISRA-M23-039 (best-effort-cleanup) - best effort
            (void)memCpy(grown, sink.dynBuf, sink.len);
            io_.freeFn(sink.dynBuf);
            sink.dynBuf = grown;
            sink.cap    = nextCap;
        }
        sink.dynBuf[sink.len++] = ch;
        return true;
    }

    /// @brief Initialise `sink` from `sp` and `args`.
    /// @param sp Parsed specification.
    /// @param args Active variadic argument list.
    /// @param sink Output sink state.
    /// @param initCap Initial `%m` heap capacity in bytes.
    /// @return False on `%m` allocation failure.
    // misra-cpp23-exempt: MISRA-M23-020 (constexpr-cpp23) - consumes variadic args via va_arg
    bool initSink(const ScanfSpec& sp, VarArgs& args, StringSink& sink, size_t initCap = 32U) const noexcept
    {
        sink     = StringSink {};
        sink.cap = initCap;
        if (!sp.suppress && !sp.allocateBuf)
            sink.dst = va_arg(args, char*);
        else if (!sp.suppress && sp.allocateBuf)
            sink.mDst = va_arg(args, char**);
        if (sink.mDst != nullptr) {
            sink.dynBuf = static_cast<char*>(io_.alloc(sink.cap));
            if (sink.dynBuf == nullptr)
                return false;
        }
        // else: intentionally unhandled
        return true;
    }

    /// @brief Finalise `sink` after scanning `%s` or `%[...]`.
    /// @param sink Active string sink.
    /// @param sp Parsed specification.
    /// @param allocFailed True when dynamic growth failed.
    /// @param eofHit True when EOF terminated scanning with zero bytes.
    /// @return Resulting `ScanfStatus`.
    ScanfStatus finishSink(StringSink& sink, const ScanfSpec& sp, bool allocFailed, bool eofHit) noexcept
    {
        if (allocFailed) {
            if (sink.dynBuf != nullptr)
                io_.freeFn(sink.dynBuf);
            return ScanfStatus::StopEof;
        }
        if (sink.len == 0U) {
            if (sink.dynBuf != nullptr)
                io_.freeFn(sink.dynBuf);
            return eofHit ? ScanfStatus::StopEof : ScanfStatus::StopMatch;
        }
        if (sink.dst != nullptr)
            sink.dst[sink.len] = '\0';
        if (sink.mDst != nullptr) {
            sink.dynBuf[sink.len] = '\0';
            *sink.mDst            = sink.dynBuf;
        }
        if (!sp.suppress)
            ++assigned_;
        return ScanfStatus::Continue;
    }

    /// @brief Read `count` raw characters into optional `outBuf`.
    /// @param outBuf Destination buffer, or `nullptr` when suppressed.
    /// @param count Number of bytes required.
    /// @return True when all `count` bytes were read before EOF.
    // misra-cpp23-exempt: MISRA-M23-019 (constexpr-cpp23) - mutates state via member call, reference, or local pointer
    bool readExactChars(char* outBuf, size_t count) noexcept
    {
        for (size_t got = 0U; got < count; ++got) {
            const int c = nextCh();
            if (c < 0)
                return false;
            if (outBuf != nullptr)
                outBuf[got] = static_cast<char>(c);
        }
        return true;
    }

    /// @brief Execute `%c` conversion.
    /// @param sp Parsed specification.
    /// @param args Active variadic argument list.
    /// @return Resulting `ScanfStatus`.
    ScanfStatus scanChar(const ScanfSpec& sp, VarArgs& args) noexcept
    {
        const size_t count = (sp.width == 0U) ? 1U : sp.width;
        StringSink sink {};
        if (!initSink(sp, args, sink, count))
            return ScanfStatus::StopEof;
        if (!readExactChars(sink.dst != nullptr ? sink.dst : sink.dynBuf, count)) {
            if (sink.dynBuf != nullptr)
                io_.freeFn(sink.dynBuf);
            return ScanfStatus::StopEof;
        }
        if (sink.mDst != nullptr)
            *sink.mDst = sink.dynBuf;
        if (!sp.suppress)
            ++assigned_;
        return ScanfStatus::Continue;
    }

    /// @brief Execute `%[...]` conversion.
    /// @param fmt Format cursor positioned after `[`; advanced past `]`.
    /// @param sp Parsed specification.
    /// @param args Active variadic argument list.
    /// @return Resulting `ScanfStatus`.
    // misra-cpp23-exempt: MISRA-M23-019 (constexpr-cpp23) - mutates state via member call, reference, or local pointer
    ScanfStatus scanBracket(const char*& fmt, const ScanfSpec& sp, VarArgs& args) noexcept
    {
        bool invert = false;
        bool map[256] {};
        parseScanfScanset(fmt, map, invert);
        StringSink sink {};
        if (!initSink(sp, args, sink))
            return ScanfStatus::StopEof;
        const size_t maxRead = (sp.width == 0U) ? static_cast<size_t>(-1) : sp.width;
        bool eofHit          = false;
        bool allocFailed     = false;
        while (sink.len < maxRead) {
            const int c = nextCh();
            if (c < 0) {
                eofHit = true;
                break;
            }
            if ((map[static_cast<uint8_t>(c)] != invert) == false) {
                pushCh(c);
                break;
            }
            if (!appendSinkChar(sink, static_cast<char>(c))) {
                allocFailed = true;
                break;
            }
        }
        return finishSink(sink, sp, allocFailed, eofHit);
    }

    /// @brief Execute `%s` conversion after skipping leading whitespace.
    /// @param sp Parsed specification.
    /// @param args Active variadic argument list.
    /// @return Resulting `ScanfStatus`.
    // misra-cpp23-exempt: MISRA-M23-019 (constexpr-cpp23) - mutates state via member call, reference, or local pointer
    ScanfStatus scanString(const ScanfSpec& sp, VarArgs& args) noexcept
    {
        StringSink sink {};
        if (!initSink(sp, args, sink))
            return ScanfStatus::StopEof;
        const size_t maxRead = (sp.width == 0U) ? static_cast<size_t>(-1) : sp.width;
        bool allocFailed     = false;
        while (sink.len < maxRead) {
            const int c = nextCh();
            if ((c < 0) || (isSpace(c) != 0)) {
                pushCh(c);
                break;
            }
            if (!appendSinkChar(sink, static_cast<char>(c))) {
                allocFailed = true;
                break;
            }
        }
        return finishSink(sink, sp, allocFailed, false);
    }

    /// @brief Resolve initial numeric base for a `scanf` integer specifier.
    /// @param spec Conversion specifier character.
    /// @return Initial base (`0`, `8`, `10`, or `16`).
    static constexpr int scanfIntBase(char spec) noexcept
    {
        if (spec == 'o')
            return 8;
        if ((spec == 'x') || (spec == 'X') || (spec == 'p'))
            return 16;
        return spec == 'i' ? 0 : 10;
    }

    /// @brief Read optional `0` / `0x` radix prefix for `readIntToken`.
    /// @param tok Token buffer.
    /// @param maxTok Maximum token length.
    /// @param tlen Active token length.
    /// @param c Current lookahead byte.
    /// @param base Input/output numeric base.
    /// @return True when `"0x"` was consumed without trailing hex digits yet.
    // misra-cpp23-exempt: MISRA-M23-019 (constexpr-cpp23) - mutates state via member call, reference, or local pointer
    bool readIntRadixPrefix(char* tok, size_t maxTok, size_t& tlen, int& c, int& base) noexcept
    {
        if ((base != 0) && (base != 16))
            return false;
        if ((tlen >= maxTok) || (c != '0')) {
            if (base == 0)
                base = 10;
            return false;
        }
        tok[tlen++] = '0';
        c           = nextCh();
        if ((tlen < maxTok) && ((c == 'x') || (c == 'X'))) {
            tok[tlen++] = static_cast<char>(c);
            c           = nextCh();
            base        = 16;
            return true;
        }
        if (base == 0)
            base = 8;
        return false;
    }

    /// @brief Validate that a collected integer token has at least one digit.
    /// @param tok Null-terminated token buffer.
    /// @param tlen Byte length of `tok`.
    /// @param hexPrefixOnly True when `"0x"` had no following hex digits.
    /// @return True when `tok` is valid.
    static constexpr bool isValidIntTok(const char* tok, size_t tlen, bool hexPrefixOnly) noexcept
    {
        if (hexPrefixOnly || (tlen == 0U))
            return false;
        return !((tlen == 1U) && ((tok[0] == '+') || (tok[0] == '-')));
    }

    /// @brief Read an integer token for `%d`/`%i`/`%u`/`%o`/`%x`/`%X`/`%p`.
    /// @param sp Parsed specification.
    /// @param tok Output null-terminated token buffer (`128` bytes).
    /// @param outBase Output resolved numeric base.
    /// @return True when a valid integer token was read.
    // misra-cpp23-exempt: MISRA-M23-019 (constexpr-cpp23) - mutates state via member call, reference, or local pointer
    bool readIntToken(const ScanfSpec& sp, char tok[128], int& outBase) noexcept
    {
        const size_t maxTok = ((sp.width == 0U) || (sp.width >= 128U)) ? 127U : sp.width;
        size_t tlen         = 0U;
        int c               = nextCh();
        if ((tlen < maxTok) && ((c == '+') || (c == '-'))) {
            tok[tlen++] = static_cast<char>(c);
            c           = nextCh();
        }
        outBase            = scanfIntBase(sp.spec);
        bool hexPrefixOnly = readIntRadixPrefix(tok, maxTok, tlen, c, outBase);
        while ((tlen < maxTok) && (c >= 0) && (digitValue(static_cast<char>(c), outBase) >= 0)) {
            tok[tlen++]   = static_cast<char>(c);
            c             = nextCh();
            hexPrefixOnly = false;
        }
        pushCh(c);
        tok[tlen] = '\0';
        return isValidIntTok(tok, tlen, hexPrefixOnly);
    }

    /// @brief Execute integer or pointer (`%d`/`%i`/`%u`/`%o`/`%x`/`%X`/`%p`) conversion.
    /// @param sp Parsed specification.
    /// @param args Active variadic argument list.
    /// @return Resulting `ScanfStatus`.
    ScanfStatus scanInteger(const ScanfSpec& sp, VarArgs& args) noexcept
    {
        char tok[128] {};
        int base = 10;
        if (!readIntToken(sp, tok, base))
            return ScanfStatus::StopMatch;
        char* endp   = nullptr;
        int dummyErr = 0;
        if ((sp.spec == 'd') || (sp.spec == 'i')) {
            const int64_t v = strToLL(tok, &endp, base, dummyErr);
            if ((endp == tok) || (*endp != '\0'))
                return ScanfStatus::StopMatch;
            if (!sp.suppress) {
                storeSignedScanf(va_arg(args, void*), sp.lenMod, v);
                ++assigned_;
            }
            return ScanfStatus::Continue;
        }
        const uint64_t v = strToULL(tok, &endp, base, dummyErr);
        if (endp == tok)
            return ScanfStatus::StopMatch;
        if (!sp.suppress) {
            if (sp.spec == 'p')
                *va_arg(args, void**) = __builtin_bit_cast(void*, static_cast<uintptr_t>(v));
            else
                storeUnsignedScanf(va_arg(args, void*), sp.lenMod, v);
            ++assigned_;
        }
        return ScanfStatus::Continue;
    }

    /// @brief Read optional `(...)` payload following `nan`.
    /// @param tok Token buffer.
    /// @param tlen Active token length.
    /// @param maxTok Maximum token length.
    /// @param c Current lookahead byte.
    // misra-cpp23-exempt: MISRA-M23-019 (constexpr-cpp23) - mutates state via member call, reference, or local pointer
    void readNanPayload(char* tok, size_t& tlen, size_t maxTok, int& c) noexcept
    {
        if ((c != '(') || (tlen >= maxTok))
            return;
        tok[tlen++] = '(';
        c           = nextCh();
        while ((tlen < maxTok) && (c >= 0) && ((isAlnum(c) != 0) || (c == '_'))) {
            tok[tlen++] = static_cast<char>(c);
            c           = nextCh();
        }
        if ((c == ')') && (tlen < maxTok)) {
            tok[tlen++] = ')';
            c           = nextCh();
        }
    }

    /// @brief Read `inf`, `infinity`, or `nan(...)` float token into `tok`.
    /// @param tok Token buffer.
    /// @param tlen Active token length.
    /// @param maxTok Maximum token length.
    /// @param c Current lookahead byte; updated past consumed bytes.
    // misra-cpp23-exempt: MISRA-M23-019 (constexpr-cpp23) - mutates state via member call, reference, or local pointer
    void readSpecialFloatTok(char* tok, size_t& tlen, size_t maxTok, int& c) noexcept
    {
        const bool isInfStart = ((c == 'i') || (c == 'I'));
        const char* word      = isInfStart ? "infinity" : "nan";
        for (size_t i = 0U; (word[i] != '\0') && (tlen < maxTok); ++i) {
            const char uc = static_cast<char>(word[i] - 'a' + 'A');
            if ((c != word[i]) && (c != uc))
                break;
            tok[tlen++] = static_cast<char>(c);
            c           = nextCh();
        }
        if (!isInfStart && (tlen >= 3U))
            readNanPayload(tok, tlen, maxTok, c);
    }

    /// @brief Read optional signed decimal exponent (`e`/`E` or `p`/`P`) into `tok`.
    /// @param tok Token buffer.
    /// @param tlen Active token length.
    /// @param maxTok Maximum token length.
    /// @param c Current lookahead byte; updated past consumed bytes.
    // misra-cpp23-exempt: MISRA-M23-019 (constexpr-cpp23) - mutates state via member call, reference, or local pointer
    void readFloatExpTok(char* tok, size_t& tlen, size_t maxTok, int& c) noexcept
    {
        tok[tlen++] = static_cast<char>(c);
        c           = nextCh();
        if ((tlen < maxTok) && ((c == '+') || (c == '-'))) {
            tok[tlen++] = static_cast<char>(c);
            c           = nextCh();
        }
        while ((tlen < maxTok) && (c >= 0) && (isDigit(c) != 0)) {
            tok[tlen++] = static_cast<char>(c);
            c           = nextCh();
        }
    }

    /// @brief Read consecutive digits matching `pred` into `tok`.
    /// @tparam PredFn Predicate taking `int`.
    /// @param tok Token buffer.
    /// @param tlen Active token length.
    /// @param maxTok Maximum token length.
    /// @param c Current lookahead byte.
    /// @param pred Character classification predicate.
    /// @return Number of digits consumed.
    template <typename PredFn>
    // misra-cpp23-exempt: MISRA-M23-019 (constexpr-cpp23) - mutates state via member call, reference, or local pointer
    size_t readFloatDigits(char* tok, size_t& tlen, size_t maxTok, int& c, PredFn pred) noexcept
    {
        size_t count = 0U;
        while ((tlen < maxTok) && (c >= 0) && pred(c)) {
            tok[tlen++] = static_cast<char>(c);
            c           = nextCh();
            ++count;
        }
        return count;
    }

    /// @brief Read hexadecimal floating-point digits and optional `p` exponent into `tok`.
    /// @param tok Token buffer.
    /// @param tlen Active token length.
    /// @param maxTok Maximum token length.
    /// @param c Current lookahead byte positioned at `'x'`/`'X'`.
    // misra-cpp23-exempt: MISRA-M23-019 (constexpr-cpp23) - mutates state via member call, reference, or local pointer
    void readHexFloatTok(char* tok, size_t& tlen, size_t maxTok, int& c) noexcept
    {
        tok[tlen++]      = static_cast<char>(c);
        c                = nextCh();
        size_t hexDigits = readFloatDigits(tok, tlen, maxTok, c, [](int ch) noexcept { return isXdigit(ch); });
        if ((tlen < maxTok) && (c == '.')) {
            tok[tlen++] = '.';
            c           = nextCh();
            hexDigits += readFloatDigits(tok, tlen, maxTok, c, [](int ch) noexcept { return isXdigit(ch); });
        }
        if ((hexDigits != 0U) && (tlen < maxTok) && ((c == 'p') || (c == 'P')))
            readFloatExpTok(tok, tlen, maxTok, c);
    }

    /// @brief Read decimal floating-point digits and optional `e` exponent into `tok`.
    /// @param tok Token buffer.
    /// @param tlen Active token length.
    /// @param maxTok Maximum token length.
    /// @param c Current lookahead byte.
    /// @return True when at least one digit was present.
    // misra-cpp23-exempt: MISRA-M23-019 (constexpr-cpp23) - mutates state via member call, reference, or local pointer
    bool readDecFloatTok(char* tok, size_t& tlen, size_t maxTok, int& c) noexcept
    {
        size_t digits = ((tlen > 0U) && (tok[tlen - 1U] == '0')) ? 1U : 0U;
        digits += readFloatDigits(tok, tlen, maxTok, c, [](int ch) noexcept { return isDigit(ch); });
        if ((tlen < maxTok) && (c == '.')) {
            tok[tlen++] = '.';
            c           = nextCh();
            digits += readFloatDigits(tok, tlen, maxTok, c, [](int ch) noexcept { return isDigit(ch); });
        }
        if (digits == 0U)
            return false;
        if ((tlen < maxTok) && ((c == 'e') || (c == 'E')))
            readFloatExpTok(tok, tlen, maxTok, c);
        return true;
    }

    /// @brief Test whether `c` can start an `inf`/`nan` floating-point token.
    /// @param c Candidate character.
    /// @return True for `i`, `I`, `n`, or `N`.
    static constexpr bool isSpecialFloatStart(int c) noexcept
    {
        return (c == 'i') || (c == 'I') || (c == 'n') || (c == 'N');
    }

    /// @brief Read a floating-point token (special, hex, or decimal) into `tok`.
    /// @param maxTok Maximum token length.
    /// @param tok Output null-terminated token buffer.
    /// @param tlen Output token length.
    /// @return True when a syntactically valid float token was collected.
    // misra-cpp23-exempt: MISRA-M23-019 (constexpr-cpp23) - mutates state via member call, reference, or local pointer
    bool readFloatToken(size_t maxTok, char* tok, size_t& tlen) noexcept
    {
        tlen  = 0U;
        int c = nextCh();
        if ((tlen < maxTok) && ((c == '+') || (c == '-'))) {
            tok[tlen++] = static_cast<char>(c);
            c           = nextCh();
        }
        bool ok = true;
        if ((tlen < maxTok) && isSpecialFloatStart(c)) {
            readSpecialFloatTok(tok, tlen, maxTok, c);
        } else if ((tlen < maxTok) && (c == '0')) {
            tok[tlen++] = '0';
            c           = nextCh();
            if ((tlen < maxTok) && ((c == 'x') || (c == 'X')))
                readHexFloatTok(tok, tlen, maxTok, c);
            else
                ok = readDecFloatTok(tok, tlen, maxTok, c);
        } else {
            ok = readDecFloatTok(tok, tlen, maxTok, c);
        }
        pushCh(c);
        tok[tlen] = '\0';
        return ok;
    }

    /// @brief Execute floating-point (`%f`/`%e`/`%g`) conversion.
    /// @param sp Parsed specification.
    /// @param args Active variadic argument list.
    /// @return Resulting `ScanfStatus`.
    ScanfStatus scanFloat(const ScanfSpec& sp, VarArgs& args) noexcept
    {
        char tok[512] {};
        const size_t maxTok = ((sp.width == 0U) || (sp.width >= sizeof(tok))) ? (sizeof(tok) - 1U) : sp.width;
        size_t tlen         = 0U;
        if (!readFloatToken(maxTok, tok, tlen))
            return ScanfStatus::StopMatch;
        char* endp     = nullptr;
        int dummyErr   = 0;
        const double d = strToDouble(tok, &endp, dummyErr);
        if (endp != tok + tlen)
            return ScanfStatus::StopMatch;
        if (!sp.suppress) {
            if (sp.lenMod == LengthMod::LongDouble)
                *va_arg(args, long double*) = static_cast<long double>(d);
            else if (sp.lenMod == LengthMod::Long)
                *va_arg(args, double*) = d;
            else
                *va_arg(args, float*) = static_cast<float>(d);
            ++assigned_;
        }
        return ScanfStatus::Continue;
    }

    /// @brief Test whether `spec` is an integer or pointer `scanf` specifier.
    /// @param spec Conversion character.
    /// @return True for `d`, `i`, `u`, `o`, `x`, `X`, or `p`.
    static constexpr bool isScanfIntSpec(char spec) noexcept
    {
        return (spec == 'd') || (spec == 'i') || isUnsignedSpec(spec) || (spec == 'p');
    }

    /// @brief Dispatch one parsed `scanf` conversion specifier.
    /// @param fmt Format cursor (advanced for `%[...]`).
    /// @param sp Parsed specification.
    /// @param args Active variadic argument list.
    /// @return Resulting `ScanfStatus`.
    // misra-cpp23-exempt: MISRA-M23-019 (constexpr-cpp23) - mutates state via member call, reference, or local pointer
    ScanfStatus dispatchSpec(const char*& fmt, const ScanfSpec& sp, VarArgs& args) noexcept
    {
        if (sp.spec == 'n') {
            if (!sp.suppress)
                storePrintfCount(sp.lenMod, static_cast<int>(consumed_), args);
            return ScanfStatus::Continue;
        }
        if (sp.spec == 'c')
            return scanChar(sp, args);
        if (sp.spec == '[')
            return scanBracket(fmt, sp, args);

        skipInputSpace();
        const int peek = nextCh();
        if (peek < 0)
            return ScanfStatus::StopEof;
        pushCh(peek);

        if (sp.spec == 's')
            return scanString(sp, args);
        if (isScanfIntSpec(sp.spec))
            return scanInteger(sp, args);
        if (isDecFloatSpec(sp.spec))
            return scanFloat(sp, args);
        return ScanfStatus::StopMatch;
    }

    /// @brief Underlying stream and heap callback bundle.
    Io& io_;
    /// @brief Count of input bytes consumed so far.
    size_t consumed_ { 0U };
    /// @brief Count of successfully assigned conversions.
    int assigned_ { 0 };
};

} // namespace detail

/// @brief Parse formatted input from `io` into `ap`.
/// @tparam Io `ScanfIo` callback bundle type.
/// @param io Bundled input and heap callbacks.
/// @param fmt Null-terminated `scanf` format string.
/// @param ap Variadic destination argument list.
/// @return Assigned item count, or `-1` (`EOF`) on input failure before first assignment.
/// @satisfies POSIX-2024-STR-001-21
template <typename Io> inline int parseScanf(Io io, const char* fmt, VarArgs ap) noexcept
{
    if (fmt == nullptr)
        return -1;
    VarArgs args;
    va_copy(args, ap); // misra-cpp23-exempt: MISRA-M23-012 (std-byteswap-unreachable) - POSIX C ABI
    detail::ScanfEngine<Io> engine(io);
    const int rc = engine.run(fmt, args);
    va_end(args);
    return rc;
}

/// @brief Convenience overload of `parseScanf` without a `%m` deallocator callback.
/// @tparam GetFn Callable returning next `int` byte or `-1` on end of stream.
/// @tparam UngetFn Callable accepting one `int` byte to push back.
/// @tparam AllocFn Callable allocating `size_t` bytes for `%m` outputs.
/// @param getc Input byte callback.
/// @param ungetc Pushback byte callback.
/// @param alloc Heap allocator callback for `%m` outputs.
/// @param fmt Null-terminated `scanf` format string.
/// @param ap Variadic destination argument list.
/// @return Assigned item count, or `-1` (`EOF`) on input failure before first assignment.
/// @satisfies POSIX-2024-STR-001-21
template <typename GetFn, typename UngetFn, typename AllocFn>
inline int parseScanf(GetFn&& getc, UngetFn&& ungetc, AllocFn&& alloc, const char* fmt, VarArgs ap) noexcept
{
    return parseScanf(makeScanfIo(getc, ungetc, alloc, [](void*) noexcept {}), fmt, ap);
}

} // namespace victorios::libc
