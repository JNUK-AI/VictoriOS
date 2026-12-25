#include "victorios/elf/UserStack.hpp"
#include "victorios/fs/Ext2Fs.hpp"
#include "victorios/libc/Allocator.hpp"
#include "victorios/libc/PatternOps.hpp"
#include "victorios/libc/PrintfScanf.hpp"
#include "victorios/net/NetStack.hpp"
#include "victorios/sys/DispatchGuards.hpp"

#include <stdarg.h>
#include <stddef.h>
#include <stdint.h>
#include <stdlib.h>

namespace {

/// @brief Bounded host page mapper backing `HeapAllocator` fuzz sequences.
struct FuzzPageMapper {
    /// @brief Track mapped regions for leak-free cleanup per fuzz input.
    struct Mapping {
        void* ptr { nullptr };
        size_t bytes { 0U };
    };
    /// @brief Fixed array of live allocations.
    Mapping maps[16] { };

    /// @brief Map aligned memory from the host allocator within a strict cap.
    /// @param bytes Requested byte size.
    /// @return Mapped pointer or `nullptr` when cap reached.
    void* mapPages(size_t bytes) noexcept
    {
        if (bytes == 0U || bytes > 262144U)
            return nullptr;
        for (auto& m : maps) {
            if (m.ptr == nullptr) {
                void* p = calloc(1U, bytes);
                if (p == nullptr)
                    return nullptr;
                m.ptr   = p;
                m.bytes = bytes;
                return p;
            }
        }
        return nullptr;
    }

    /// @brief Release a previously mapped host buffer.
    /// @param ptr Pointer returned by `mapPages`.
    /// @param bytes Byte size passed to `mapPages`.
    void unmapPages(void* ptr, size_t bytes) noexcept
    {
        (void)bytes;
        for (auto& m : maps) {
            if (m.ptr == ptr) {
                free(m.ptr);
                m.ptr   = nullptr;
                m.bytes = 0U;
                return;
            }
        }
    }

    /// @brief Release all remaining allocations after one fuzz iteration.
    void releaseAll() noexcept
    {
        for (auto& m : maps) {
            if (m.ptr != nullptr) {
                free(m.ptr);
                m.ptr   = nullptr;
                m.bytes = 0U;
            }
        }
    }
};

/// @brief In-memory 512-byte sector device backing `Ext2Fs` fuzzing.
struct FuzzBlockDevice {
    /// @brief Raw disk image bytes.
    uint8_t storage[65536] { };

    /// @brief Read `count` 512-byte sectors from `lba` into `dst`.
    /// @param lba Starting sector index.
    /// @param count Sector count.
    /// @param dst Destination byte span.
    /// @return True when range fits in `storage` and `dst`.
    bool readSectors(uint64_t lba, uint32_t count, victorios::types::Span<uint8_t> dst) noexcept
    {
        const uint64_t off   = lba * 512ULL;
        const uint64_t bytes = static_cast<uint64_t>(count) * 512ULL;
        if (off > sizeof(storage) || bytes > sizeof(storage) - off || bytes > dst.size())
            return false;
        for (size_t i = 0U; i < bytes; ++i)
            dst[i] = storage[off + i];
        return true;
    }

    /// @brief Write `count` 512-byte sectors from `src` to `lba`.
    /// @param lba Starting sector index.
    /// @param count Sector count.
    /// @param src Source byte span.
    /// @return True when range fits in `storage` and `src`.
    bool writeSectors(uint64_t lba, uint32_t count, victorios::types::Span<const uint8_t> src) noexcept
    {
        const uint64_t off   = lba * 512ULL;
        const uint64_t bytes = static_cast<uint64_t>(count) * 512ULL;
        if (off > sizeof(storage) || bytes > sizeof(storage) - off || bytes > src.size())
            return false;
        for (size_t i = 0U; i < bytes; ++i)
            storage[off + i] = src[i];
        return true;
    }

    /// @brief Flush storage writes (no-op in RAM).
    /// @return Always true.
    static bool flush() noexcept
    {
        return true;
    }

    /// @brief Return total 512-byte sectors in `storage`.
    /// @return Sector count (`128`).
    static uint64_t sectorCount() noexcept
    {
        return sizeof(storage) / 512ULL;
    }

    /// @brief Report initialized block device state.
    /// @return Always true.
    static bool isInitialized() noexcept
    {
        return true;
    }
};

/// @brief Single-frame mock `NetFrameDevice` delivering one fuzzed Ethernet frame.
struct FuzzNicDevice {
    /// @brief Raw frame payload.
    const uint8_t* frameData { nullptr };
    /// @brief Raw frame byte length.
    size_t frameLen { 0U };
    /// @brief Delivery toggle ensuring at most one frame per poll.
    bool delivered { false };
    /// @brief Static mock `MAC` address.
    uint8_t mac[6] { 0x52U, 0x54U, 0x00U, 0x12U, 0x34U, 0x56U };

    /// @brief Drop outbound frames during fuzzing.
    /// @param frame Unused outbound bytes.
    /// @return Always true.
    static bool transmitFrame(victorios::types::Span<const uint8_t> frame) noexcept
    {
        (void)frame;
        return true;
    }

    /// @brief Deliver the fuzzed frame once per `pollRx` call.
    /// @param outFrame Destination frame buffer.
    /// @param outLen Output copied byte count.
    /// @return True on first call when input is non-empty.
    bool receiveFrame(victorios::types::Span<uint8_t> outFrame, size_t& outLen) noexcept
    {
        outLen = 0U;
        if (delivered || frameData == nullptr || frameLen == 0U)
            return false;
        delivered      = true;
        const size_t n = frameLen < outFrame.size() ? frameLen : outFrame.size();
        for (size_t i = 0U; i < n; ++i)
            outFrame[i] = frameData[i];
        outLen = n;
        return true;
    }

    /// @brief Return mock `MAC` address pointer.
    /// @return Six-byte `MAC` address.
    const uint8_t* macAddress() const noexcept
    {
        return mac;
    }

    /// @brief Report initialized mock `NIC` state.
    /// @return Always true.
    static bool isInitialized() noexcept
    {
        return true;
    }
};

/// @brief Invoke `formatPrintf` with a variadic argument list.
/// @param out Output buffer.
/// @param cap Output buffer capacity.
/// @param fmt Format string.
/// @param ... Format arguments.
/// @return Character count emitted.
int callFormatPrintf(char* out, size_t cap, const char* fmt, ...) noexcept
{
    size_t pos = 0U;
    auto emit  = [&](char ch) noexcept {
        if (pos + 1U < cap)
            out[pos] = ch;
        ++pos;
    };
    va_list ap;
    va_start(ap, fmt);
    const int n = victorios::libc::formatPrintf(emit, fmt, ap);
    va_end(ap);
    if (cap > 0U)
        out[pos < cap ? pos : cap - 1U] = '\0';
    return n;
}

/// @brief Invoke `parseScanf` over an in-memory text buffer.
/// @param input Source text buffer.
/// @param fmt Format string.
/// @param ... Destination pointers.
/// @return Matched item count.
int callParseScanf(const char* input, const char* fmt, ...) noexcept
{
    size_t idx  = 0U;
    auto getcFn = [&]() noexcept -> int {
        if (input[idx] == '\0')
            return -1;
        return static_cast<unsigned char>(input[idx++]);
    };
    auto ungetcFn = [&](int ch) noexcept {
        if (ch >= 0 && idx > 0U)
            --idx;
    };
    auto allocFn = [&](size_t n) noexcept -> void* { return n <= 1024U ? malloc(n) : nullptr; };
    va_list ap;
    va_start(ap, fmt);
    const int n = victorios::libc::parseScanf(
        victorios::libc::makeScanfIo(getcFn, ungetcFn, allocFn, [](void* p) noexcept { free(p); }), fmt, ap);
    va_end(ap);
    return n;
}

} // namespace

/// @brief Structure-aware `libFuzzer` entry point covering core OS subsystems.
/// @param data Raw fuzz input bytes.
/// @param size Number of bytes in `data`.
/// @return Always zero.
extern "C" int LLVMFuzzerTestOneInput(const uint8_t* data, size_t size)
{
    if (data == nullptr || size == 0U)
        return 0;

    const uint8_t mode     = static_cast<uint8_t>(data[0] % 6U);
    const uint8_t* payload = data + 1U;
    const size_t len       = size - 1U;

    char text[128] { };
    const size_t copyLen = len < 127U ? len : 127U;
    for (size_t i = 0U; i < copyLen; ++i)
        text[i] = static_cast<char>(payload[i]);

    switch (mode) {
    case 0U: {
        char out[256] { };
        const int prec                         = len > 0U ? static_cast<int>(payload[0]) : 6;
        const int width                        = len > 1U ? static_cast<int>(payload[1]) : 0;
        static const char* const kPrintfFmts[] = { "%*.*a", "%*.*A", "%*.*f", "%*.*e", "%*.*g", "%*.*Lf", "%*.*Le" };
        const size_t pfIdx                     = len > 0U ? (payload[0] % 7U) : 0U;
        if (pfIdx >= 5U)
            (void)callFormatPrintf(out, sizeof(out), kPrintfFmts[pfIdx], width, prec, 1.25L);
        else
            (void)callFormatPrintf(out, sizeof(out), kPrintfFmts[pfIdx], width, prec, -3.5);

        static const char* const kScanfAllocFmts[] = { "%mc", "%4mc", "%ms", "%m[a-z0-9]" };
        const size_t sfIdx                         = len > 1U ? (payload[1] % 5U) : 0U;
        if (sfIdx < 4U) {
            char* heapStr  = nullptr;
            const bool oom = len > 2U && (payload[2] & 1U) != 0U;
            size_t idx     = 0U;
            auto getcFn
                = [&]() noexcept -> int { return text[idx] == '\0' ? -1 : static_cast<unsigned char>(text[idx++]); };
            auto ungetcFn = [&](int ch) noexcept {
                if (ch >= 0 && idx > 0U)
                    --idx;
            };
            auto allocFn  = [&](size_t n) noexcept -> void* { return (!oom && n <= 1024U) ? malloc(n) : nullptr; };
            auto callScan = [&](const char* fmt, ...) noexcept -> int {
                va_list ap;
                va_start(ap, fmt);
                const int n = victorios::libc::parseScanf(
                    victorios::libc::makeScanfIo(getcFn, ungetcFn, allocFn, [](void* p) noexcept { free(p); }), fmt,
                    ap);
                va_end(ap);
                return n;
            };
            (void)callScan(kScanfAllocFmts[sfIdx], &heapStr);
            free(heapStr);
        } else {
            int a = 0;
            char tok[32] { };
            (void)callParseScanf(text, "%d %31s", &a, tok);
        }
        break;
    }
    case 1U: {
        FuzzPageMapper mapper;
        victorios::libc::HeapAllocator<FuzzPageMapper> alloc(mapper);
        void* ptrs[8] { };
        for (size_t i = 0U; i + 1U < len && i < 32U; i += 2U) {
            const uint8_t op  = payload[i] & 7U;
            const size_t slot = payload[i + 1U] & 7U;
            const size_t req  = (static_cast<size_t>(payload[i + 1U]) * 16U) & 0xFFFU;
            if (op == 0U) {
                if (ptrs[slot] != nullptr)
                    alloc.deallocate(ptrs[slot]);
                ptrs[slot] = alloc.allocate(req);
            } else if (op == 1U) {
                if (ptrs[slot] != nullptr)
                    alloc.deallocate(ptrs[slot]);
                void* aligned = nullptr;
                if (alloc.alignedAllocate(&aligned, 64U, req) == 0)
                    ptrs[slot] = aligned;
            } else if (op == 2U) {
                ptrs[slot] = alloc.reallocate(ptrs[slot], req);
            } else if (op == 3U) {
                alloc.deallocate(ptrs[slot]);
                alloc.deallocate(ptrs[slot]);
                ptrs[slot] = nullptr;
            } else {
                void* big = alloc.allocate(70000U + req);
                alloc.deallocate(big);
                alloc.deallocate(big);
            }
        }
        for (void* p : ptrs)
            alloc.deallocate(p);
        mapper.releaseAll();
        break;
    }
    case 2U: {
        const size_t half = copyLen / 2U;
        char pat[64] { };
        char str[64] { };
        for (size_t i = 0U; i < half && i < 63U; ++i)
            pat[i] = text[i];
        for (size_t i = 0U; i < (copyLen - half) && i < 63U; ++i)
            str[i] = text[half + i];
        victorios::libc::RegexProgram prog { };
        const int cflags = (len > 0U && (payload[0] & 1U) != 0U) ? 1 : 0;
        if (victorios::libc::compileRegex(prog, pat, cflags) == 0) {
            victorios::libc::RegexMatch matches[4] { };
            (void)victorios::libc::execRegex(prog, str, 4U, matches, 0);
        }
        (void)victorios::libc::fnMatch(pat, str, cflags);
        break;
    }
    case 3U: {
        FuzzBlockDevice dev;
        const size_t n = len < sizeof(dev.storage) ? len : sizeof(dev.storage);
        for (size_t i = 0U; i < n; ++i)
            dev.storage[i] = payload[i];
        victorios::fs::Ext2Fs<FuzzBlockDevice> fs;
        if (fs.mount(dev)) {
            uint8_t buf[64] { };
            uint32_t ino = 0U;
            (void)fs.readInode(2U, 0ULL, victorios::types::Span<uint8_t>(buf, sizeof(buf)));
            (void)fs.openPath(victorios::types::StringView(text, copyLen), 0U, 0644U, ino);
            fs.unmount();
        }
        break;
    }
    case 4U: {
        victorios::net::NetStack stack;
        stack.reset();
        stack.seedEntropy(victorios::types::Span<const uint8_t>(payload, len < 32U ? len : 32U));
        FuzzNicDevice nic { payload, len, false };
        stack.pollRx(nic, 100ULL);
        break;
    }
    default: {
        uint8_t stackBuf[512] { };
        uint64_t rsp                              = 0ULL;
        const victorios::types::StringView argv[] = { victorios::types::StringView(text, copyLen) };
        (void)victorios::elf::UserStackBuilder::build(
            victorios::elf::UserStackRequest {
                .stackBuf     = stackBuf,
                .stackTopVirt = victorios::mm::kUserStackTop,
                .argv         = argv,
                .envp         = { },
                .auxv         = { },
                .randomBytes  = victorios::types::Span<const uint8_t>(payload, len < 16U ? len : 16U),
            },
            rsp);
        uint64_t pages = 0ULL;
        uint64_t start = 0ULL;
        uint64_t end   = 0ULL;
        (void)victorios::sys::computeShmBackingPages(len, 1024ULL, pages);
        (void)victorios::sys::computeRelroProtectionBounds(len, len, (len & 1U) != 0U, start, end);
        break;
    }
    }
    return 0;
}
