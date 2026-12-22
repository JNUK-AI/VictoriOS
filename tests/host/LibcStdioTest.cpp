#include "victorios/libc/PrintfScanf.hpp"
#include "victorios/libc/Runtime.hpp"
#include "victorios/libc/StdioCore.hpp"

#include <cstdarg>
#include <cstdlib>
#include <cstring>
#include <gtest/gtest.h>
#include <string>
#include <vector>

namespace {

std::string formatHelper(const char* fmt, ...)
{
    std::string out;
    va_list ap;
    va_start(ap, fmt);
    const int n = victorios::libc::formatPrintf([&](char ch) { out.push_back(ch); }, fmt, ap);
    va_end(ap);
    EXPECT_EQ(n, static_cast<int>(out.size()));
    return out;
}

int scanHelper(const char* input, const char* fmt, ...)
{
    size_t pos = 0U;
    const size_t len = std::strlen(input);
    va_list ap;
    va_start(ap, fmt);
    const int rc = victorios::libc::parseScanf(
        [&]() -> int { return pos < len ? static_cast<uint8_t>(input[pos++]) : -1; },
        [&](int) {
            if (pos > 0U)
                --pos;
        },
        [](size_t bytes) -> void* { return std::malloc(bytes); },
        [](void* p) { std::free(p); }, fmt, ap);
    va_end(ap);
    return rc;
}

class MockFileIo {
public:
    int64_t readFd(int fd, void* dst, size_t count, int& outErrno) noexcept
    {
        if (fd != validFd) {
            outErrno = 9;
            return -1LL;
        }
        if (readPos >= fileData.size())
            return 0LL;
        const size_t avail = fileData.size() - readPos;
        const size_t n = count < avail ? count : avail;
        std::memcpy(dst, fileData.data() + readPos, n);
        readPos += n;
        return static_cast<int64_t>(n);
    }

    int64_t writeFd(int fd, const void* src, size_t count, int& outErrno) noexcept
    {
        if (fd != validFd) {
            outErrno = 9;
            return -1LL;
        }
        const auto* b = static_cast<const uint8_t*>(src);
        writtenData.insert(writtenData.end(), b, b + count);
        return static_cast<int64_t>(count);
    }

    int64_t seekFd(int fd, int64_t offset, int whence, int& outErrno) noexcept
    {
        if (fd != validFd) {
            outErrno = 9;
            return -1LL;
        }
        int64_t next = 0LL;
        if (whence == 0)
            next = offset;
        else if (whence == 1)
            next = static_cast<int64_t>(readPos) + offset;
        else
            next = static_cast<int64_t>(fileData.size()) + offset;
        if (next < 0LL) {
            outErrno = 22;
            return -1LL;
        }
        readPos = static_cast<size_t>(next);
        return next;
    }

    int closeFd(int fd, int& outErrno) noexcept
    {
        if (fd != validFd) {
            outErrno = 9;
            return -1;
        }
        closed = true;
        return 0;
    }

    int validFd { 3 };
    std::vector<uint8_t> fileData;
    std::vector<uint8_t> writtenData;
    size_t readPos { 0U };
    bool closed { false };
};

class MockIpcFileTransport {
public:
    int64_t syscall3(uint64_t num, uint64_t a0, uint64_t a1, uint64_t a2) noexcept
    {
        (void)a0;
        (void)a2;
        if (num == static_cast<uint64_t>(victorios::abi::SyscallNumber::IpcCall)) {
            auto* req = reinterpret_cast<const victorios::ipc::IpcMessage*>(a1);
            auto* rep = reinterpret_cast<victorios::ipc::IpcMessage*>(a2);
            lastOp = req->label;
            if (req->label == static_cast<uint64_t>(victorios::ipc::PosixOp::Read)) {
                const char msg[] = "hello";
                std::memcpy(buffer.data, msg, 5U);
                rep->regs[0] = 5ULL;
                return 0LL;
            }
            rep->regs[0] = static_cast<uint64_t>(nextReply);
            return 0LL;
        }
        return 0LL;
    }

    int64_t syscall4(uint64_t, uint64_t, uint64_t, uint64_t, uint64_t) noexcept
    {
        return 0LL;
    }

    victorios::ipc::SharedIpcBuffer* sharedBuffer() noexcept
    {
        return &buffer;
    }

    victorios::ipc::SharedIpcBuffer buffer { };
    uint64_t lastOp { 0ULL };
    int64_t nextReply { 3LL };
};

} // namespace

TEST(LibcStdioTest, FormatsAllPrintfSpecifiersAndFlags)
{
    EXPECT_EQ(formatHelper("%d %i %u %o %x %#X", -42, 7, 42U, 077U, 0xabU, 0xabU),
        "-42 7 42 77 ab 0XAB");
    EXPECT_EQ(formatHelper("%+05d %-5s %.3s %*d", 12, "hi", "abcdef", 4, 9),
        "+0012 hi    abc    9");
    EXPECT_EQ(formatHelper("%p %p %c %%", nullptr, reinterpret_cast<void*>(0x1234ULL), 'Z'),
        "(nil) 0x1234 Z %");

    int countPos = 0;
    EXPECT_EQ(formatHelper("abc%ndef", &countPos), "abcdef");
    EXPECT_EQ(countPos, 3);

    EXPECT_EQ(formatHelper("%.2f %.1e %g %g", 3.14159, 1250.0, 0.00001, 42.5),
        "3.14 1.2e+03 1e-05 42.5");
    EXPECT_EQ(formatHelper("%f %f", __builtin_huge_val(), __builtin_nan("")), "inf nan");
    EXPECT_EQ(formatHelper("%F %E %G", __builtin_huge_val(), 1e105, 0.0005),
        "INF 1.000000E+105 0.0005");
    EXPECT_EQ(formatHelper("%#.0f %#g %06.2f", 4.0, 4.0, -1.5), "4. 4.00000 -01.50");
    EXPECT_EQ(formatHelper("% d %#o %#x %-6d %#08x %.0d", 5, 8U, 0x1aU, 3, 0x1aU, 0),
        " 5 010 0x1a 3      0x00001a ");
    EXPECT_EQ(formatHelper("%*.*s %s %-3c %-7p", -5, 2, "abcd", nullptr, 'A', nullptr),
        "ab    (null) A   (nil)  ");
    EXPECT_EQ(formatHelper("%hhd %hd %ld %lld %zu %td %jd",
                  static_cast<int>(static_cast<signed char>(-5)),
                  static_cast<int>(static_cast<short>(-12)), -100L, -200LL,
                  static_cast<size_t>(7U), static_cast<ptrdiff_t>(8), static_cast<intmax_t>(9)),
        "-5 -12 -100 -200 7 8 9");
    EXPECT_EQ(formatHelper("%hhu %hu %lu %llu %q",
                  static_cast<unsigned int>(250U), static_cast<unsigned int>(1000U), 2000UL, 3000ULL),
        "250 1000 2000 3000 %q");
}

TEST(LibcStdioTest, ParsesAllScanfSpecifiersIncludingSuppressionAndAlloc)
{
    int a = 0;
    unsigned int b = 0U;
    char word[16] { };
    char* mStr = nullptr;
    double d = 0.0;
    int charsRead = 0;

    const int n = scanHelper("99 -12 0x1f hello world 2.5", "%*d %d %x %15s %ms %lf%n",
        &a, &b, word, &mStr, &d, &charsRead);
    EXPECT_EQ(n, 5);
    EXPECT_EQ(a, -12);
    EXPECT_EQ(b, 0x1FU);
    EXPECT_STREQ(word, "hello");
    ASSERT_NE(mStr, nullptr);
    EXPECT_STREQ(mStr, "world");
    std::free(mStr);
    EXPECT_DOUBLE_EQ(d, 2.5);
    EXPECT_EQ(charsRead, 27);

    char scanBuf[16] { };
    EXPECT_EQ(scanHelper("abc123", "%[a-z]", scanBuf), 1);
    EXPECT_STREQ(scanBuf, "abc");
    EXPECT_EQ(scanHelper("123abc", "%[^a-z]", scanBuf), 1);
    EXPECT_STREQ(scanBuf, "123");
    EXPECT_EQ(scanHelper("]ab", "%[]a-z]", scanBuf), 1);
    EXPECT_STREQ(scanBuf, "]ab");

    signed char sc = 0;
    short sh = 0;
    long sl = 0;
    long long sll = 0;
    unsigned char uc = 0U;
    unsigned short uh = 0U;
    unsigned long ul = 0UL;
    unsigned long long ull = 0ULL;
    unsigned int uo = 0U;
    void* ptrOut = nullptr;
    char ch3[4] { };
    int i1 = 0;
    int i2 = 0;
    int i3 = 0;
    float flt = 0.0f;
    EXPECT_EQ(scanHelper("-1 -2 -3 -4 5 6 7 8 77 0x1234 XYZ % 42 077 0x1a 1.5e+2",
                  "%hhd %hd %ld %lld %hhu %hu %lu %llu %o %p %3c %% %i %i %i %f",
                  &sc, &sh, &sl, &sll, &uc, &uh, &ul, &ull, &uo, &ptrOut, ch3, &i1, &i2, &i3, &flt),
        15);
    EXPECT_EQ(sc, -1);
    EXPECT_EQ(sh, -2);
    EXPECT_EQ(sl, -3L);
    EXPECT_EQ(sll, -4LL);
    EXPECT_EQ(uo, 077U);
    EXPECT_EQ(i1, 42);
    EXPECT_EQ(i2, 077);
    EXPECT_EQ(i3, 0x1A);
    EXPECT_FLOAT_EQ(flt, 150.0f);

    char* longScan = nullptr;
    std::string fortyA(40U, 'a');
    EXPECT_EQ(scanHelper(fortyA.c_str(), "%m[a-z]", &longScan), 1);
    ASSERT_NE(longScan, nullptr);
    EXPECT_EQ(std::strlen(longScan), 40U);
    std::free(longScan);

    int dummy = 0;
    EXPECT_EQ(scanHelper("", "%d", &dummy), -1);
    EXPECT_EQ(scanHelper("xyz", "abc %d", &dummy), 0);
}

TEST(LibcStdioTest, FormatsFloatsExactlyAndSupportsAllNLengths)
{
    // Exact decimal expansion at high precision.
    EXPECT_EQ(formatHelper("%.30f", 0.1), "0.100000000000000005551115123126");
    EXPECT_EQ(formatHelper("%.1022f", 0.0).size(), 1024U);
    EXPECT_EQ(formatHelper("%f", 0.5), "0.500000");
    EXPECT_EQ(formatHelper("%.1e", 1250.0), "1.2e+03"); // round half to even
    EXPECT_EQ(formatHelper("%.1e", 1350.0), "1.4e+03");
    EXPECT_EQ(formatHelper("%g", 0.00001), "1e-05");
    EXPECT_EQ(formatHelper("%g", 42.5), "42.5");
    EXPECT_EQ(formatHelper("%.12g", 100000000002500.0), "1.00000000002e+14");
    EXPECT_EQ(formatHelper("%e", 0.0), "0.000000e+00");
    EXPECT_EQ(formatHelper("%.3f", 9.9999), "10.000");
    EXPECT_EQ(formatHelper("%#.0f", 2.5), "2.");
    EXPECT_EQ(formatHelper("%.0f", 2.5), "2");
    EXPECT_EQ(formatHelper("%+07.2f", 3.14159), "+003.14");

    // %n with every length modifier.
    int ni = -1;
    long nl = -1;
    long long nll = -1;
    short nh = -1;
    signed char nhh = -1;
    size_t nz = 0U;
    uintmax_t nj = 0U;
    const int total = static_cast<int>(formatHelper("%3d%n%ln%lln%hn%hhn%zn%jn", 42, &ni, &nl, &nll,
        &nh, &nhh, &nz, &nj)
            .size());
    EXPECT_EQ(ni, 3);
    EXPECT_EQ(nl, 3);
    EXPECT_EQ(nll, 3);
    EXPECT_EQ(nh, 3);
    EXPECT_EQ(nhh, 3);
    EXPECT_EQ(nz, 3U);
    EXPECT_EQ(nj, 3U);
    EXPECT_EQ(total, 3);
}

TEST(LibcStdioTest, FormatsHexFloatsExactly)
{
    EXPECT_EQ(formatHelper("%a", 0.0), "0x0p+0");
    EXPECT_EQ(formatHelper("%a", 1.0), "0x1p+0");
    EXPECT_EQ(formatHelper("%a", 0.1), "0x1.999999999999ap-4");
    EXPECT_EQ(formatHelper("%.0a", 3.45), "0x2p+1");
    EXPECT_EQ(formatHelper("%.3a", 1.0), "0x1.000p+0");
    EXPECT_EQ(formatHelper("%#a", 1.0), "0x1.p+0");
    EXPECT_EQ(formatHelper("%A", 255.0), "0X1.FEP+7");
    EXPECT_EQ(formatHelper("%a", -2.5), "-0x1.4p+1");
    EXPECT_EQ(formatHelper("%la", 0.0), "0x0p+0");
    EXPECT_EQ(formatHelper("%la", 1.0), "0x1p+0");
    EXPECT_EQ(formatHelper("%La", 1.0L), "0x1p+0");

    union {
        long double f;
        struct {
            uint64_t m;
            uint16_t se;
        } i;
    } ld80 { };
    ld80.f = 0.0L;
    ld80.i.m = 1ULL << 63U;
    EXPECT_EQ(formatHelper("%La", ld80.f), "0x1p-16382");
    ld80.i.m = (1ULL << 63U) + 1ULL;
    EXPECT_EQ(formatHelper("%La", ld80.f), "0x1.0000000000000002p-16382");
    ld80.f = 1.0L;
    ld80.i.m = 0ULL;
    EXPECT_EQ(formatHelper("%La", ld80.f), "nan");
    EXPECT_EQ(formatHelper("%LA", ld80.f), "NAN");
    ld80.f = __builtin_huge_vall();
    EXPECT_EQ(formatHelper("%La", ld80.f), "inf");

    // High-precision %a/%A streams digits directly without overflowing stack buffers.
    const std::string p200 = formatHelper("%.200a", 1.0);
    EXPECT_EQ(p200.size(), 207U); // "0x1." + 200 zeros + "p+0"
    EXPECT_EQ(p200.substr(0U, 4U), "0x1.");
    EXPECT_EQ(p200.substr(p200.size() - 3U), "p+0");
    EXPECT_EQ(formatHelper("%.200A", 1.0).substr(0U, 4U), "0X1.");
    EXPECT_EQ(formatHelper("%.200a", 0.0).size(), 207U);
    EXPECT_EQ(formatHelper("%.*a", 250, 1.5).size(), 257U);
}

TEST(LibcStdioTest, FormatsWideStringsAndWideChars)
{
    auto wfmt = [](const wchar_t* fmt, ...) {
        std::wstring o;
        va_list ap;
        va_start(ap, fmt);
        victorios::libc::formatWPrintf([&](wchar_t wc) { o.push_back(wc); }, fmt, ap);
        va_end(ap);
        return o;
    };
    EXPECT_EQ(wfmt(L"%d", 123), L"123");
    EXPECT_EQ(wfmt(L"%lc", 0x20ac), std::wstring(L"\x20ac"));
    EXPECT_EQ(wfmt(L"%s", "hi"), L"hi");
    EXPECT_EQ(wfmt(L"%5.1f", 3.14159), L"  3.1");
}

TEST(LibcStdioTest, CoversScanfAndFormatEdgeBranches)
{
    double d = 0.0;
    int n = -1, x = -1;
    unsigned int u = 0U;
    // "0" alone parses as zero; "0xx" fails %x but consumes "0x".
    EXPECT_EQ(scanHelper("0", "%lf", &d), 1);
    EXPECT_DOUBLE_EQ(d, 0.0);
    EXPECT_EQ(scanHelper("0", "%f%c", &d, &x), 1); // %c hits EOF
    EXPECT_EQ(scanHelper("0xx", "%x%n", &u, &n), 0);
    // Bare hex prefix fails float conversion.
    EXPECT_EQ(scanHelper("0x", "%lf", &d), 0);
    EXPECT_EQ(scanHelper("0x1p", "%lf", &d), 0);
    // Width-limited float token.
    EXPECT_EQ(scanHelper("123.456", "%5lf", &d), 1);
    EXPECT_DOUBLE_EQ(d, 123.4);
    // Hex float with fraction and negative exponent.
    EXPECT_EQ(scanHelper("-0x1.8p-1", "%lf", &d), 1);
    EXPECT_DOUBLE_EQ(d, -0.75);
    // infinity spelled out.
    EXPECT_EQ(scanHelper("Infinity", "%lf", &d), 1);
    EXPECT_TRUE(__builtin_isinf(d));
    // Wide %ls and precision-limited %s.
    auto wfmt = [](const wchar_t* fmt, ...) {
        std::wstring o;
        va_list ap;
        va_start(ap, fmt);
        victorios::libc::formatWPrintf([&](wchar_t wc) { o.push_back(wc); }, fmt, ap);
        va_end(ap);
        return o;
    };
    EXPECT_EQ(wfmt(L"%ls", L"hello"), L"hello");
    EXPECT_EQ(wfmt(L"%.2ls", L"hello"), L"he");
    EXPECT_EQ(wfmt(L"%ls", static_cast<const wchar_t*>(nullptr)), L"(null)");
    EXPECT_EQ(wfmt(L"%20.3a|%-8.1f|", 0.5, 2.0), L"          0x1.000p-1|2.0     |");
}

TEST(LibcStdioTest, ParsesScanfFloatsWithHexAndEdgeCases)
{
    double d = 0.0;
    int n = -1;
    // Hex float parses fully.
    EXPECT_EQ(scanHelper("0x1234p56", "%lf", &d), 1);
    EXPECT_DOUBLE_EQ(d, 0x1234p56);
    // Dangling exponent marker: no match, token consumed.
    EXPECT_EQ(scanHelper("10e", "%lf", &d), 0);
    EXPECT_EQ(scanHelper("0x1p 12", "%lf%n", &d, &n), 0);
    // inf and nan forms.
    EXPECT_EQ(scanHelper("inf", "%lf", &d), 1);
    EXPECT_TRUE(__builtin_isinf(d));
    EXPECT_EQ(scanHelper("-nan", "%lf", &d), 1);
    EXPECT_TRUE(__builtin_isnan(d));
    // Exact round-trip of a long decimal.
    EXPECT_EQ(scanHelper("0.1e-10", "%lf", &d), 1);
    EXPECT_DOUBLE_EQ(d, 0.1e-10);
}

TEST(LibcStdioTest, StreamsBufferFlushSeekUngetAndGetdelim)
{
    int flags = 0;
    bool r = false;
    bool w = false;
    bool a = false;
    EXPECT_TRUE(victorios::libc::parseOpenMode("r+b", flags, r, w, a));
    EXPECT_TRUE(r && w && !a);
    EXPECT_TRUE(victorios::libc::parseOpenMode("w+", flags, r, w, a));
    EXPECT_TRUE(victorios::libc::parseOpenMode("r", flags, r, w, a));
    EXPECT_TRUE(victorios::libc::parseOpenMode("ae", flags, r, w, a));
    EXPECT_TRUE(w && a && ((flags & victorios::libc::kOpenCloExec) != 0));
    EXPECT_FALSE(victorios::libc::parseOpenMode("z", flags, r, w, a));
    EXPECT_FALSE(victorios::libc::parseOpenMode("", flags, r, w, a));
    EXPECT_FALSE(victorios::libc::parseOpenMode(nullptr, flags, r, w, a));
    EXPECT_FALSE(victorios::libc::parseOpenMode("rx", flags, r, w, a));

    MockFileIo io;
    const char text[] = "line1\nline2\n";
    io.fileData.assign(text, text + sizeof(text) - 1U);
    victorios::libc::StreamOps<MockFileIo> ops(io, &std::realloc, &std::free);

    uint8_t rbuf[64] { };
    victorios::libc::FileStream rstream {
        3, true, false, false, false, false, false, victorios::libc::BufferMode::Full, rbuf, sizeof(rbuf),
        0U, 0U, 0U, false, 0U, nullptr
    };

    int err = 0;
    char line[32] { };
    ASSERT_NE(ops.getLineFixed(line, sizeof(line), &rstream, err), nullptr);
    EXPECT_STREQ(line, "line1\n");
    EXPECT_EQ(ops.tell(&rstream, err), 6LL);
    EXPECT_EQ(ops.ungetChar(&rstream, 'X'), 'X');
    EXPECT_EQ(ops.getChar(&rstream, err), 'X');

    char* dynLine = nullptr;
    size_t dynCap = 0U;
    const int64_t gLen = ops.getDelim(&dynLine, &dynCap, '\n', &rstream, std::realloc, err);
    EXPECT_EQ(gLen, 6LL);
    EXPECT_STREQ(dynLine, "line2\n");
    std::free(dynLine);

    EXPECT_EQ(ops.seek(&rstream, 0LL, 0, err), 0);
    EXPECT_EQ(ops.getChar(&rstream, err), 'l');
    EXPECT_EQ(ops.seek(&rstream, 1LL, 1, err), 0);
    EXPECT_EQ(ops.seek(&rstream, 0LL, 2, err), 0);
    EXPECT_EQ(ops.getChar(&rstream, err), -1);
    EXPECT_EQ(ops.close(&rstream, err), 0);
    EXPECT_TRUE(io.closed);

    // Unbuffered stream + error paths.
    victorios::libc::FileStream ustream {
        3, true, true, false, false, false, false, victorios::libc::BufferMode::Unbuffered, nullptr, 0U,
        0U, 0U, 0U, false, 0U, nullptr
    };
    EXPECT_EQ(ops.writeBytes(&ustream, "ub", 2U, err), 2U);
    io.readPos = 0U;
    char ubuf[4] { };
    EXPECT_EQ(ops.readBytes(&ustream, ubuf, 4U, err), 4U);
    EXPECT_EQ(ops.ungetChar(&ustream, 'Q'), 'Q');
    EXPECT_EQ(ops.ungetChar(&ustream, 'Z'), -1);
    EXPECT_EQ(ops.getChar(&ustream, err), 'Q');

    std::string longLine(160U, 'L');
    longLine.push_back('\n');
    io.fileData.assign(longLine.begin(), longLine.end());
    io.readPos = 0U;
    dynLine = nullptr;
    dynCap = 0U;
    EXPECT_EQ(ops.getDelim(&dynLine, &dynCap, '\n', &ustream, std::realloc, err), 161LL);
    std::free(dynLine);

    victorios::libc::FileStream badStream { };
    EXPECT_EQ(ops.flush(&badStream, err), -1);
    EXPECT_EQ(ops.writeBytes(&badStream, "x", 1U, err), 0U);
    EXPECT_EQ(ops.readBytes(&badStream, ubuf, 1U, err), 0U);
    EXPECT_EQ(ops.seek(&badStream, 0LL, 0, err), -1);
    EXPECT_EQ(ops.tell(&badStream, err), -1LL);
    EXPECT_EQ(ops.close(&badStream, err), -1);

    io.writtenData.clear();
    uint8_t wbuf[16] { };
    victorios::libc::FileStream wstream {
        3, false, true, false, false, false, false, victorios::libc::BufferMode::Line, wbuf, sizeof(wbuf),
        0U, 0U, 0U, false, 0U, nullptr
    };
    EXPECT_EQ(ops.writeBytes(&wstream, "hi", 2U, err), 2U);
    EXPECT_TRUE(io.writtenData.empty());
    EXPECT_EQ(ops.putChar(&wstream, '\n', err), '\n');
    EXPECT_EQ(io.writtenData.size(), 3U);
}

TEST(LibcStdioTest, MemoryStreamsSupportFmemopenAndOpenMemstreamSemantics)
{
    MockFileIo io;
    victorios::libc::StreamOps<MockFileIo> ops(io, &std::realloc, &std::free);
    int err = 0;

    // fmemopen-style fixed buffer: reads stop at the content end, and a
    // read at EOF leaves the caller's buffer untouched.
    char buf[16] { };
    std::memcpy(buf, "hello", 6U);
    victorios::libc::FileStream fmem { };
    fmem.readable = true;
    fmem.writable = true;
    fmem.mode = victorios::libc::BufferMode::Unbuffered;
    fmem.mem = reinterpret_cast<uint8_t*>(buf);
    fmem.memCap = 10U;
    fmem.memLen = 5U;
    fmem.memPos = 0LL;

    char line[10] = { 't', 'e', 's', 't' };
    ASSERT_NE(ops.getLineFixed(line, sizeof(line), &fmem, err), nullptr);
    EXPECT_STREQ(line, "hello");
    EXPECT_EQ(ops.getLineFixed(line, sizeof(line), &fmem, err), nullptr);
    EXPECT_EQ(line[0], 'h');

    // Writes land directly in the caller buffer; seeks are bounds-checked.
    EXPECT_EQ(ops.seek(&fmem, 5LL, 0, err), 0);
    EXPECT_EQ(ops.writeBytes(&fmem, "104", 3U, err), 3U);
    EXPECT_STREQ(buf, "hello104");
    EXPECT_EQ(ops.tell(&fmem, err), 8LL);
    EXPECT_EQ(ops.seek(&fmem, 6LL, 1, err), -1);
    EXPECT_EQ(err, 22);
    EXPECT_EQ(ops.tell(&fmem, err), 8LL);
    // Pushback works on memory streams.
    EXPECT_EQ(ops.ungetChar(&fmem, 'Z'), 'Z');
    EXPECT_EQ(ops.getChar(&fmem, err), 'Z');
    // Fixed-buffer overflow fails with an error instead of corrupting memory.
    EXPECT_EQ(ops.seek(&fmem, 9LL, 0, err), 0);
    EXPECT_EQ(ops.writeBytes(&fmem, "abc", 3U, err), 0U);
    EXPECT_EQ(err, 27);

    // open_memstream-style growable buffer publishes pointer and length.
    uint8_t* grow = static_cast<uint8_t*>(std::malloc(128U));
    ASSERT_NE(grow, nullptr);
    char* outPtr = nullptr;
    size_t outSize = 0U;
    victorios::libc::FileStream ms { };
    ms.readable = true;
    ms.writable = true;
    ms.mode = victorios::libc::BufferMode::Unbuffered;
    ms.mem = grow;
    ms.memCap = 128U;
    ms.memGrow = true;
    ms.memOutPtr = &outPtr;
    ms.memOutSize = &outSize;
    EXPECT_EQ(ops.seek(&ms, 1LL, 1, err), 0);
    EXPECT_EQ(ops.putChar(&ms, 'q', err), 'q');
    EXPECT_EQ(ops.flush(&ms, err), 0);
    EXPECT_EQ(outPtr, reinterpret_cast<char*>(grow));
    EXPECT_EQ(outSize, 2U);
    EXPECT_EQ(outPtr[0], '\0');
    EXPECT_EQ(outPtr[1], 'q');
    EXPECT_EQ(outPtr[2], '\0');
    EXPECT_EQ(ops.seek(&ms, -3LL, 1, err), -1);
    EXPECT_EQ(ops.tell(&ms, err), 2LL);
    // A write past the capacity grows the buffer via realloc.
    const std::string big(200U, 'B');
    EXPECT_EQ(ops.writeBytes(&ms, big.data(), big.size(), err), big.size());
    EXPECT_EQ(outSize, 202U);
    EXPECT_EQ(ops.close(&ms, err), 0);
    // The buffer grew, so the published pointer is the one to free.
    std::free(outPtr);
}

TEST(LibcStdioTest, ExercisesIpcClientOpenReadSeekClose)
{
    MockIpcFileTransport transport;
    victorios::libc::IpcClient client(transport);
    int err = 0;

    EXPECT_EQ(client.openPath("/etc/motd", 0, 0644U, err), 3);
    EXPECT_EQ(client.openPath("", 0, 0644U, err), -1);
    EXPECT_EQ(client.openPath(nullptr, 0, 0644U, err), -1);

    char buf[8] { };
    EXPECT_EQ(client.readFd(3, buf, 5U, err), 5LL);
    EXPECT_EQ(std::memcmp(buf, "hello", 5U), 0);
    EXPECT_EQ(client.seekFd(3, 0LL, 0, err), 3LL);
    transport.nextReply = 0LL;
    EXPECT_EQ(client.closeFd(3, err), 0);
}

TEST(LibcStdioTest, ScanfPercentMFreesOldBuffersOnGrowthAndMismatch)
{
    size_t allocCount = 0U;
    size_t freeCount = 0U;
    auto runTracked = [&](const char* input, const char* fmt, char** outPtr) -> int {
        size_t pos = 0U;
        const size_t len = std::strlen(input);
        auto call = [&](const char* f, ...) -> int {
            va_list ap;
            va_start(ap, f);
            const int rc = victorios::libc::parseScanf(
                [&]() -> int { return pos < len ? static_cast<uint8_t>(input[pos++]) : -1; },
                [&](int) {
                    if (pos > 0U)
                        --pos;
                },
                [&](size_t bytes) -> void* {
                    ++allocCount;
                    return std::malloc(bytes);
                },
                [&](void* p) {
                    ++freeCount;
                    std::free(p);
                },
                f, ap);
            va_end(ap);
            return rc;
        };
        return call(fmt, outPtr);
    };

    const std::string longWord(80U, 'x');
    char* resStr = nullptr;
    ASSERT_EQ(runTracked(longWord.c_str(), "%ms", &resStr), 1);
    ASSERT_NE(resStr, nullptr);
    EXPECT_EQ(std::strlen(resStr), 80U);
    EXPECT_GT(allocCount, 1U);
    EXPECT_EQ(freeCount + 1U, allocCount);
    std::free(resStr);

    allocCount = 0U;
    freeCount = 0U;
    char* resSet = nullptr;
    ASSERT_EQ(runTracked(longWord.c_str(), "%m[x]", &resSet), 1);
    ASSERT_NE(resSet, nullptr);
    EXPECT_EQ(std::strlen(resSet), 80U);
    EXPECT_EQ(freeCount + 1U, allocCount);
    std::free(resSet);

    // Match failure frees initial allocation immediately.
    allocCount = 0U;
    freeCount = 0U;
    char* miss = nullptr;
    EXPECT_EQ(runTracked("12345", "%m[a-z]", &miss), 0);
    EXPECT_EQ(allocCount, 1U);
    EXPECT_EQ(freeCount, 1U);

    // %mc and %4mc allocate dynamic buffers instead of corrupting char**.
    allocCount = 0U;
    freeCount = 0U;
    char* mcBuf = nullptr;
    ASSERT_EQ(runTracked("ABCD", "%4mc", &mcBuf), 1);
    ASSERT_NE(mcBuf, nullptr);
    EXPECT_EQ(std::memcmp(mcBuf, "ABCD", 4U), 0);
    std::free(mcBuf);

    // Short read on %4mc frees the allocated buffer and leaves caller pointer untouched.
    allocCount = 0U;
    freeCount = 0U;
    char* sentinel = reinterpret_cast<char*>(static_cast<uintptr_t>(0x1234ULL));
    char* shortMc = sentinel;
    EXPECT_EQ(runTracked("AB", "%4mc", &shortMc), -1);
    EXPECT_EQ(shortMc, sentinel);
    EXPECT_EQ(allocCount, 1U);
    EXPECT_EQ(freeCount, 1U);
}

TEST(LibcStdioTest, ScanfPercentMFailsClosedOnOomAndLongDoubleSyncsVaList)
{
    // Allocator failing on first or growth call must not assign nullptr or leak.
    size_t failAfter = 0U;
    size_t liveAllocs = 0U;
    auto runOom = [&](const char* input, const char* fmt, char** outPtr) -> int {
        size_t pos = 0U;
        const size_t len = std::strlen(input);
        size_t calls = 0U;
        auto call = [&](const char* f, ...) -> int {
            va_list ap;
            va_start(ap, f);
            const int rc = victorios::libc::parseScanf(
                [&]() -> int { return pos < len ? static_cast<uint8_t>(input[pos++]) : -1; },
                [&](int) {
                    if (pos > 0U)
                        --pos;
                },
                [&](size_t bytes) -> void* {
                    if (calls++ >= failAfter)
                        return nullptr;
                    ++liveAllocs;
                    return std::malloc(bytes);
                },
                [&](void* p) {
                    if (p != nullptr) {
                        --liveAllocs;
                        std::free(p);
                    }
                },
                f, ap);
            va_end(ap);
            return rc;
        };
        return call(fmt, outPtr);
    };

    char* untouched = reinterpret_cast<char*>(static_cast<uintptr_t>(0xBEEFULL));
    failAfter = 0U;
    EXPECT_EQ(runOom("hello", "%ms", &untouched), -1);
    EXPECT_EQ(untouched, reinterpret_cast<char*>(static_cast<uintptr_t>(0xBEEFULL)));
    EXPECT_EQ(liveAllocs, 0U);

    EXPECT_EQ(runOom("hello", "%4mc", &untouched), -1);
    EXPECT_EQ(untouched, reinterpret_cast<char*>(static_cast<uintptr_t>(0xBEEFULL)));

    // OOM on growth frees initial buffer and leaves outPtr untouched.
    const std::string bigToken(80U, 'z');
    failAfter = 1U;
    EXPECT_EQ(runOom(bigToken.c_str(), "%ms", &untouched), -1);
    EXPECT_EQ(untouched, reinterpret_cast<char*>(static_cast<uintptr_t>(0xBEEFULL)));
    EXPECT_EQ(liveAllocs, 0U);

    failAfter = 1U;
    EXPECT_EQ(runOom(bigToken.c_str(), "%m[z]", &untouched), -1);
    EXPECT_EQ(untouched, reinterpret_cast<char*>(static_cast<uintptr_t>(0xBEEFULL)));
    EXPECT_EQ(liveAllocs, 0U);

    // %Lf in formatPrintf pops long double from va_list without desyncing trailing %s.
    auto fmtStr = [](const char* fmt, ...) -> std::string {
        std::string out;
        va_list ap;
        va_start(ap, fmt);
        (void)victorios::libc::formatPrintf([&](char c) { out.push_back(c); }, fmt, ap);
        va_end(ap);
        return out;
    };
    const long double ldVal = 3.25L;
    EXPECT_EQ(fmtStr("%.2Lf|%s", ldVal, "ok"), "3.25|ok");

    // %Lf in parseScanf parses into long double*.
    long double parsedLd = 0.0L;
    char tail[8] { };
    auto scanLd = [&](const char* input, const char* fmt, ...) -> int {
        size_t pos = 0U;
        const size_t len = std::strlen(input);
        va_list ap;
        va_start(ap, fmt);
        const int rc = victorios::libc::parseScanf(
            [&]() -> int { return pos < len ? static_cast<uint8_t>(input[pos++]) : -1; },
            [&](int) {
                if (pos > 0U)
                    --pos;
            },
            [](size_t b) { return std::malloc(b); }, fmt, ap);
        va_end(ap);
        return rc;
    };
    ASSERT_EQ(scanLd("6.5 tail", "%Lf %7s", &parsedLd, tail), 2);
    EXPECT_DOUBLE_EQ(static_cast<double>(parsedLd), 6.5);
    EXPECT_STREQ(tail, "tail");

    // Memory stream seek/write overflow guards fail closed with EOVERFLOW (75).
    MockFileIo io;
    victorios::libc::StreamOps<MockFileIo> ops(io, &std::realloc, &std::free);
    uint8_t memBuf[16] { };
    victorios::libc::FileStream ms { };
    ms.readable = true;
    ms.writable = true;
    ms.mem = memBuf;
    ms.memCap = sizeof(memBuf);
    ms.memLen = 8U;
    ms.memPos = 8LL;
    int err = 0;
    EXPECT_EQ(ops.seek(&ms, INT64_MAX, 1, err), -1);
    EXPECT_EQ(err, 75);
    err = 0;
    EXPECT_EQ(ops.writeBytes(&ms, "x", static_cast<size_t>(INT64_MAX), err), 0U);
    EXPECT_EQ(err, 75);
}
