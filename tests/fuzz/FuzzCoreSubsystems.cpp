#include "victorios/boot/KaslrLayout.hpp"
#include "victorios/elf/PhdrWalkOps.hpp"
#include "victorios/elf/UserStack.hpp"
#include "victorios/fs/Ext2Fs.hpp"
#include "victorios/fs/MountProviderOps.hpp"
#include "victorios/hal/InputEvent.hpp"
#include "victorios/hal/Ps2Keyboard.hpp"
#include "victorios/hal/Ps2Mouse.hpp"
#include "victorios/hal/Vt100Terminal.hpp"
#include "victorios/libc/Allocator.hpp"
#include "victorios/libc/AllocatorHardening.hpp"
#include "victorios/libc/MadviseOps.hpp"
#include "victorios/libc/PatternOps.hpp"
#include "victorios/libc/PrintfScanf.hpp"
#include "victorios/libc/ThreadAtExit.hpp"
#include "victorios/net/NetStack.hpp"
#include "victorios/net/ScmRightsOps.hpp"
#include "victorios/sys/DispatchGuards.hpp"
#include "victorios/sys/ForwardSecureAudit.hpp"
#include "victorios/sys/PollBatchOps.hpp"
#include "victorios/sys/SimplexWorkerSupervisor.hpp"
#include "victorios/sys/VotedSecurityGate.hpp"

#include <assert.h>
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
    Mapping maps[16] {};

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
    uint8_t storage[65536] {};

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
/// @brief Exercise `Vt100Terminal` and `Ps2ScancodeDecoder` against adversarial fuzz inputs.
/// @param payload Fuzz byte payload.
/// @param len Payload length in bytes.
/// @satisfies VICTORIOS-VTY-005-02
static void fuzzVtySubsystems(const uint8_t* payload, size_t len) noexcept
{
    static victorios::hal::Vt100Terminal term;
    term.initialize(nullptr, 80U, 24U);
    const char* text = reinterpret_cast<const char*>(payload);
    term.write(victorios::types::StringView(text, len < 256U ? len : 256U));

    victorios::hal::Ps2ScancodeDecoder dec;
    dec.reset();
    const size_t limit = len < 128U ? len : 128U;
    for (size_t i = 0U; i < limit; ++i)
        dec.feedScancode(payload[i]);
    char ch = '\0';
    for (size_t i = 0U; i < 128U; ++i) {
        if (!dec.tryPop(ch))
            break;
    }
    (void)dec.consumeCopilotEvent();
}

/// @brief Exercise `ThreadAtExit`, `PhdrWalkOps`, and `MadviseOps` on fuzz inputs.
/// @satisfies VICTORIOS-CXXABI-004-03
/// @param payload Fuzz byte payload.
/// @param len Payload length in bytes.
static void fuzzCxxAbiSubsystems(const uint8_t* payload, size_t len) noexcept
{
    victorios::libc::ThreadAtExitRegistryImpl<8U> reg;
    static const auto kNoop = [](void* ptr) noexcept { (void)ptr; };
    const size_t regCount   = len < 10U ? len : 10U;
    for (size_t i = 0U; i < regCount; ++i) {
        const uint64_t tok = 0x10000ULL + (static_cast<uint64_t>(payload[i]) << 12U);
        (void)reg.registerDtor(kNoop, nullptr, __builtin_bit_cast(void*, tok));
    }
    if (len >= 2U) {
        const uint64_t start = 0x10000ULL + (static_cast<uint64_t>(payload[0]) << 12U);
        const uint64_t end   = start + (static_cast<uint64_t>(payload[1] & 0x0FU) << 12U);
        (void)reg.runMatchingRange(start, end);
    }
    reg.runAll();
    assert(reg.count() == 0U);

    victorios::elf::Elf64ProgramHeader phdrs[4] {};
    uint64_t bias = 0ULL;
    if (len >= 8U) {
        phdrs[0].type   = (payload[0] & 1U) != 0U ? victorios::elf::kProgramTypePhdr : victorios::elf::kProgramTypeLoad;
        phdrs[0].offset = 0ULL;
        phdrs[0].vaddr  = static_cast<uint64_t>(payload[1]) * 0x1000ULL;
        phdrs[0].filesz = 128ULL;
        phdrs[0].memsz  = static_cast<uint64_t>(payload[2] + 1U) * 0x1000ULL;
        phdrs[1].type   = victorios::elf::kProgramTypeGnuEhFrame;
        phdrs[1].memsz  = payload[3];
        const uint64_t rt = static_cast<uint64_t>(payload[4]) * 0x1000ULL + 0x400000ULL;
        (void)victorios::elf::isValidPhdrTable(rt, sizeof(victorios::elf::Elf64ProgramHeader), (payload[5] % 6U));
        (void)victorios::elf::computeStaticPieLoadBias(rt, phdrs, 2U, bias);
        (void)victorios::elf::addressInLoadedSegments(rt, bias, phdrs, 2U);
        (void)victorios::elf::findEhFramePhdr(phdrs, 2U);
        (void)victorios::libc::isValidMadviseRequest(
            rt + (payload[6] & 1U), static_cast<size_t>(payload[7]) * 4096U, static_cast<int>(payload[0]) - 2);
    }
}

/// @brief Fuzz batched poll, ancillary rights, raw mouse decoding, and mount delegation.
/// @param payload Raw fuzzer byte span.
/// @param len Payload length in bytes.
/// @satisfies VICTORIOS-CORE-005-01
void fuzzCoreReadinessSubsystems(const uint8_t* payload, size_t len) noexcept
{
    const int16_t events = len >= 2U
        ? static_cast<int16_t>(static_cast<uint16_t>(payload[0]) | (static_cast<uint16_t>(payload[1]) << 8U))
        : 0;
    const uint64_t kind
        = len >= 4U ? static_cast<uint64_t>(payload[2]) | (static_cast<uint64_t>(payload[3]) << 8U) : 0ULL;
    (void)victorios::sys::translateWirePollEvents(events, kind);
    const uint64_t ticks
        = victorios::sys::computePollSleepTicks(len >= 5U ? static_cast<int32_t>(static_cast<int8_t>(payload[4])) : 0,
            len >= 6U ? static_cast<uint64_t>(payload[5]) : 0ULL, len >= 7U && (payload[6] & 1U) != 0U);
    assert(ticks == UINT64_MAX || ticks <= 255ULL);
    assert(victorios::sys::isValidPollBatchCount(len % 65U));

    int32_t outFds[victorios::net::kMaxScmRightsFds] {};
    size_t outFdCount = 0U;
    const size_t ctrlLen
        = len < victorios::net::kMaxScmWireControlBytes ? len : victorios::net::kMaxScmWireControlBytes;
    if (victorios::net::validateScmCmsg(payload, ctrlLen, outFds, outFdCount) == 0LL)
        assert(outFdCount <= victorios::net::kMaxScmRightsFds);
    bool trunc = false;
    assert(victorios::net::computeScmDeliverCount(outFdCount, ctrlLen, trunc) <= outFdCount);

    victorios::hal::Ps2MouseDecoder mouse;
    mouse.setHasWheel(len > 0U && (payload[0] & 1U) != 0U);
    victorios::hal::InputEventQueue queue;
    const size_t mouseBytes = len < 64U ? len : 64U;
    for (size_t i = 0U; i < mouseBytes; ++i)
        mouse.feedByte(payload[i], i);
    victorios::hal::InputEvent ev {};
    while (mouse.tryPopEvent(ev))
        queue.push(ev);
    assert(queue.count() <= victorios::hal::kInputQueueCapacity);

    char pathBuf[64] {};
    const size_t pathLen = len < 63U ? len : 63U;
    for (size_t i = 0U; i < pathLen; ++i)
        pathBuf[i] = (payload[i] == 0U) ? '/' : static_cast<char>(payload[i]);
    const victorios::types::StringView pathView(pathBuf, pathLen);
    victorios::fs::ExternalMountTable table;
    if (table.registerMount(0U, pathView, 42, 0U) == 0LL) {
        uint32_t mid = 99U;
        victorios::types::StringView rel {};
        assert(table.resolvePath(pathView, 42, mid, rel) == victorios::abi::kErrDeadlk);
        assert(table.unregisterById(0U) == 0LL);
    }
}

/// @brief Exercise `SimplexSlot` timeout, trap halt, and key zeroisation transitions.
/// @param payload Raw fuzzer byte span.
/// @param len Payload length in bytes.
/// @satisfies VICTORIOS-INTRUSION-001-01
static void fuzzSimplexContainment(const uint8_t* payload, size_t len) noexcept
{
    victorios::sys::SimplexSlot slot {};
    for (size_t i = 0U; i < sizeof(slot.ephemeralKey) && i < len; ++i) {
        slot.ephemeralKey[i] = payload[i];
    }
    slot.inflightStartTick = len > 0U ? static_cast<uint64_t>(payload[0]) : 0ULL;
    const uint64_t nowTick = len > 1U ? static_cast<uint64_t>(payload[1]) * 2ULL : 0ULL;
    (void)victorios::sys::checkInflightTimeout(slot, nowTick);
    const auto reason = static_cast<victorios::sys::WorkerFaultReason>(len > 0U ? (payload[0] % 6U) : 1U);
    if (victorios::sys::handleWorkerTrap(slot, reason, 0ULL)) {
        assert(slot.halted == true);
        assert(victorios::sys::zeroiseAndQuarantine(slot) == true);
        assert(slot.keysZeroised == true);
    }
}

/// @brief Entry point invoked by `libFuzzer` with arbitrary byte sequences.
/// @satisfies VICTORIOS-VTY-005-02
extern "C" int LLVMFuzzerTestOneInput(const uint8_t* data, size_t size)
{
    if (data == nullptr || size == 0U)
        return 0;

    const uint8_t mode     = static_cast<uint8_t>(data[0] % 11U);
    const uint8_t* payload = data + 1U;
    const size_t len       = size - 1U;

    char text[128] {};
    const size_t copyLen = len < 127U ? len : 127U;
    for (size_t i = 0U; i < copyLen; ++i)
        text[i] = static_cast<char>(payload[i]);

    switch (mode) {
    case 0U: {
        char out[256] {};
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
            char tok[32] {};
            (void)callParseScanf(text, "%d %31s", &a, tok);
        }
        break;
    }
    case 1U: {
        FuzzPageMapper mapper;
        victorios::libc::HeapAllocator<FuzzPageMapper> alloc(mapper);
        void* ptrs[8] {};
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
        char pat[64] {};
        char str[64] {};
        for (size_t i = 0U; i < half && i < 63U; ++i)
            pat[i] = text[i];
        for (size_t i = 0U; i < (copyLen - half) && i < 63U; ++i)
            str[i] = text[half + i];
        victorios::libc::RegexProgram prog {};
        const int cflags = (len > 0U && (payload[0] & 1U) != 0U) ? 1 : 0;
        if (victorios::libc::compileRegex(prog, pat, cflags) == 0) {
            victorios::libc::RegexMatch matches[4] {};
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
            uint8_t buf[64] {};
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
    case 5U: {
        fuzzVtySubsystems(payload, len);
        break;
    }
    case 6U: {
        fuzzCxxAbiSubsystems(payload, len);
        break;
    }
    case 7U: {
        fuzzCoreReadinessSubsystems(payload, len);
        break;
    }
    case 8U: {
        victorios::libc::UserQuarantineRing ring {};
        ring.reset();
        uintptr_t evicted = 0U;
        for (size_t i = 0U; i < len && i < 40U; ++i) {
            (void)ring.push(static_cast<uintptr_t>(payload[i]) + 1U, evicted);
        }
        while (ring.drain(evicted)) {}
        uint8_t entropy[32] {};
        for (size_t i = 0U; i < 32U && i < len; ++i) {
            entropy[i] = payload[i];
        }
        const uint64_t sizes[victorios::boot::kKaslrSectionCount] { 4096ULL, 8192ULL, 4096ULL, 12288ULL };
        victorios::boot::KaslrSectionMap kmap {};
        if (victorios::boot::deriveKaslrOffsets(entropy, sizes, kmap)) {
            assert(victorios::boot::verifyNoSectionOverlap(kmap));
        }
        break;
    }
    case 9U: {
        fuzzSimplexContainment(payload, len);
        victorios::sys::VoteBallot ballot {};
        victorios::sys::resetVoteRound(ballot, victorios::sys::PolicyMutation::Firewall, static_cast<uint64_t>(len));
        const uint8_t voter = len > 0U ? static_cast<uint8_t>(payload[0] & 3U) : 0U;
        (void)victorios::sys::submitPolicyVote(ballot, voter, static_cast<uint64_t>(len));
        assert(!victorios::sys::commitQuorumMutation(ballot));
        victorios::sys::AuditEpochState audit {};
        uint8_t mac[32] {};
        if (victorios::sys::appendAuditRecord(
                audit, victorios::sys::AuditEventKind::FirewallDrop, static_cast<uint32_t>(len), mac)) {
            assert(audit.epoch == 1ULL);
        }
        char line[64] {};
        assert(victorios::sys::formatBosunDenialLine(
                   victorios::sys::AuditEventKind::FirewallDrop, static_cast<uint32_t>(len), line, sizeof(line))
            > 0U);
        break;
    }
    default: {
        uint8_t stackBuf[512] {};
        uint64_t rsp                              = 0ULL;
        const victorios::types::StringView argv[] = { victorios::types::StringView(text, copyLen) };
        (void)victorios::elf::UserStackBuilder::build(
            victorios::elf::UserStackRequest {
                .stackBuf     = stackBuf,
                .stackTopVirt = victorios::mm::kUserStackTop,
                .argv         = argv,
                .envp         = {},
                .auxv         = {},
                .randomBytes  = victorios::types::Span<const uint8_t>(payload, len < 16U ? len : 16U),
            },
            rsp);
        uint64_t pages = 0ULL;
        uint64_t start = 0ULL;
        uint64_t end   = 0ULL;
        (void)victorios::sys::computeShmBackingPages(len, 1024ULL, pages);
        if (victorios::sys::computeRelroProtectionBounds(len, len, (len & 1U) != 0U, start, end))
            assert(start <= end);
        break;
    }
    }
    return 0;
}
