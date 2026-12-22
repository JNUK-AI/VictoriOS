#pragma once

#include "victorios/elf/AuxVector.hpp"
#include "victorios/mm/UserSpace.hpp"
#include "victorios/types/Freestanding.hpp"

#include <stddef.h>
#include <stdint.h>

namespace victorios::elf {

/// @brief Builder for initial System V AMD64 Ring-3 stack frames (`argc`, `argv`, `envp`, `auxv`).
class UserStackBuilder {
public:
    /// @brief Push arguments, environment strings, random bytes, and auxiliary vectors onto stackBuf.
    /// @param stackBuf Contiguous backing buffer representing the top stack pages.
    /// @param stackTopVirt Exclusive upper virtual address corresponding to the end of stackBuf.
    /// @param argv Ordered array of argument strings starting with program path.
    /// @param envp Ordered array of environment variable strings.
    /// @param auxv Additional auxiliary vector pairs appended before `kAtNull`.
    /// @param outInitialRsp Output 16-byte-aligned Ring-3 stack pointer pointing to `argc`.
    /// @param randomBytes Optional 16-byte caller entropy copied into `AT_RANDOM`.
    /// @return True when all strings and pointer tables fit cleanly inside stackBuf.
    static bool build(victorios::types::Span<uint8_t> stackBuf, uint64_t stackTopVirt,
        victorios::types::Span<const victorios::types::StringView> argv,
        victorios::types::Span<const victorios::types::StringView> envp,
        victorios::types::Span<const AuxEntry> auxv,
        uint64_t& outInitialRsp,
        victorios::types::Span<const uint8_t> randomBytes = { }) noexcept
    {
        if (stackBuf.empty() || stackTopVirt < stackBuf.size()
            || stackTopVirt > victorios::mm::kUserCanonicalLimit || (stackTopVirt & 0xFULL) != 0ULL)
            return false;

        constexpr size_t kMaxArgs = 64U;
        if (argv.size() > kMaxArgs || envp.size() > kMaxArgs)
            return false;

        uint64_t argvVirt[kMaxArgs] { };
        uint64_t envpVirt[kMaxArgs] { };
        size_t cursor = stackBuf.size();

        auto pushRaw = [&](const void* src, size_t len, uint64_t& outVirt) -> bool {
            if (len > cursor)
                return false;
            cursor -= len;
            const auto* bytes = static_cast<const uint8_t*>(src);
            for (size_t i = 0U; i < len; ++i)
                stackBuf[cursor + i] = bytes[i];
            outVirt = stackTopVirt - static_cast<uint64_t>(stackBuf.size() - cursor);
            return true;
        };

        auto pushString = [&](victorios::types::StringView s, uint64_t& outVirt) -> bool {
            const size_t total = s.size() + 1U;
            if (total > cursor)
                return false;
            cursor -= total;
            for (size_t i = 0U; i < s.size(); ++i)
                stackBuf[cursor + i] = static_cast<uint8_t>(s[i]);
            stackBuf[cursor + s.size()] = 0U;
            outVirt = stackTopVirt - static_cast<uint64_t>(stackBuf.size() - cursor);
            return true;
        };

        // Copy caller CSPRNG bytes for AT_RANDOM, falling back to fixed bytes in unit tests.
        uint8_t randomSeed[16] {
            0x50U,
            0x4FU,
            0x53U,
            0x49U,
            0x58U,
            0x4FU,
            0x53U,
            0x36U,
            0xA5U,
            0x5AU,
            0x3CU,
            0xC3U,
            0x71U,
            0x17U,
            0x99U,
            0x66U,
        };
        if (randomBytes.size() >= sizeof(randomSeed)) {
            for (size_t i = 0U; i < sizeof(randomSeed); ++i)
                randomSeed[i] = randomBytes[i];
        }
        uint64_t randomVirt = 0ULL;
        if (!pushRaw(randomSeed, sizeof(randomSeed), randomVirt))
            return false;

        for (size_t i = envp.size(); i > 0U; --i) {
            if (!pushString(envp[i - 1U], envpVirt[i - 1U]))
                return false;
        }
        for (size_t i = argv.size(); i > 0U; --i) {
            if (!pushString(argv[i - 1U], argvVirt[i - 1U]))
                return false;
        }

        // Compute total qwords below strings so RSP stays 16-byte aligned at argc.
        bool hasRandomAux = false;
        for (size_t i = 0U; i < auxv.size(); ++i) {
            if (auxv[i].type == kAtRandom)
                hasRandomAux = true;
        }
        const size_t extraRandomPairs = hasRandomAux ? 0U : 1U;
        const size_t qwordCount = 1U // argc
            + argv.size() + 1U // argv + null
            + envp.size() + 1U // envp + null
            + (auxv.size() + extraRandomPairs + 1U) * 2U; // auxv + AT_RANDOM + AT_NULL

        cursor &= ~0xFULL;
        const size_t tableBytes = qwordCount * sizeof(uint64_t);
        if (tableBytes > cursor)
            return false;

        size_t tableCursor = (cursor - tableBytes) & ~0xFULL;
        size_t slot = 0U;
        auto* table = reinterpret_cast<uint64_t*>(stackBuf.data() + tableCursor);

        table[slot++] = static_cast<uint64_t>(argv.size());
        for (size_t i = 0U; i < argv.size(); ++i)
            table[slot++] = argvVirt[i];
        table[slot++] = 0ULL;
        for (size_t i = 0U; i < envp.size(); ++i)
            table[slot++] = envpVirt[i];
        table[slot++] = 0ULL;
        for (size_t i = 0U; i < auxv.size(); ++i) {
            table[slot++] = auxv[i].type;
            table[slot++] = auxv[i].value;
        }
        if (!hasRandomAux) {
            table[slot++] = kAtRandom;
            table[slot++] = randomVirt;
        }
        table[slot++] = kAtNull;
        table[slot++] = 0ULL;

        outInitialRsp = stackTopVirt - static_cast<uint64_t>(stackBuf.size() - tableCursor);
        return (outInitialRsp & 0xFULL) == 0ULL;
    }
};

} // namespace victorios::elf
