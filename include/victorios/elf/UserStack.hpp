#pragma once

#include "victorios/elf/AuxVector.hpp"
#include "victorios/mm/UserSpace.hpp"
#include "victorios/types/Freestanding.hpp"

#include <stddef.h>
#include <stdint.h>

namespace victorios::elf {

/// @brief Parameters required to populate an initial System V AMD64 Ring-3 stack frame.
/// @satisfies VICTORIOS-ELF-001-09
struct UserStackRequest {
    /// @brief Contiguous backing buffer representing the top stack pages.
    victorios::types::Span<uint8_t> stackBuf {};
    /// @brief Exclusive upper virtual address corresponding to the end of `stackBuf`.
    uint64_t stackTopVirt { 0ULL };
    /// @brief Ordered array of argument strings starting with the program path.
    victorios::types::Span<const victorios::types::StringView> argv {};
    /// @brief Ordered array of environment variable strings.
    victorios::types::Span<const victorios::types::StringView> envp {};
    /// @brief Additional auxiliary vector pairs appended before `kAtNull`.
    victorios::types::Span<const AuxEntry> auxv {};
    /// @brief Optional 16-byte caller entropy copied into `AT_RANDOM`.
    victorios::types::Span<const uint8_t> randomBytes {};
};

/// @brief Builder for initial System V AMD64 Ring-3 stack frames (`argc`, `argv`, `envp`, `auxv`).
/// @satisfies VICTORIOS-ELF-001-09
class UserStackBuilder {
public:
    /// @brief Push arguments, environment strings, random bytes, and auxiliary vectors onto the stack buffer.
    /// @param req Bundled stack buffer, virtual top address, arguments, environment, auxiliary vector, and entropy.
    /// @param outInitialRsp Output 16-byte-aligned Ring-3 stack pointer pointing to `argc`.
    /// @return True when all strings and pointer tables fit cleanly inside `req.stackBuf`.
    static bool build(const UserStackRequest& req, uint64_t& outInitialRsp) noexcept
    {
        if (!isValidRequest(req))
            return false;

        uint64_t argvVirt[kMaxArgs] {};
        uint64_t envpVirt[kMaxArgs] {};
        size_t cursor       = req.stackBuf.size();
        uint64_t randomVirt = 0ULL;
        if (!pushRandomSeed(req, cursor, randomVirt))
            return false;
        if (!pushStringList(req, req.envp, cursor, envpVirt))
            return false;
        if (!pushStringList(req, req.argv, cursor, argvVirt))
            return false;

        const bool hasRandomAux = containsRandomAux(req.auxv);
        size_t tableCursor      = 0U;
        if (!reservePointerTable(req, hasRandomAux, cursor, tableCursor))
            return false;

        const PointerTableLayout layout { argvVirt, envpVirt, randomVirt, hasRandomAux, tableCursor };
        writePointerTable(req, layout);
        outInitialRsp = req.stackTopVirt - static_cast<uint64_t>(req.stackBuf.size() - tableCursor);
        return (outInitialRsp & 0xFULL) == 0ULL;
    }

private:
    /// @brief Maximum number of arguments or environment entries permitted on the initial stack.
    static constexpr size_t kMaxArgs = 64U;

    /// @brief Validate buffer bounds, alignment, and argument/environment counts.
    /// @param req Stack build request.
    /// @return True when the request satisfies all structural preconditions.
    static bool isValidRequest(const UserStackRequest& req) noexcept
    {
        return !req.stackBuf.empty() && (req.stackTopVirt >= req.stackBuf.size())
            && (req.stackTopVirt <= victorios::mm::kUserCanonicalLimit) && ((req.stackTopVirt & 0xFULL) == 0ULL)
            && (req.argv.size() <= kMaxArgs) && (req.envp.size() <= kMaxArgs);
    }

    /// @brief Push raw bytes downward from `cursor` inside `req.stackBuf`.
    /// @param req Stack build request.
    /// @param bytes Byte slice to copy onto the stack buffer.
    /// @param cursor In-out byte offset from the start of `req.stackBuf`.
    /// @param outVirt Output Ring-3 virtual address of the pushed bytes.
    /// @return True when sufficient space remained below `cursor`.
    static bool pushRaw(const UserStackRequest& req, victorios::types::Span<const uint8_t> bytes, size_t& cursor,
        uint64_t& outVirt) noexcept
    {
        if (bytes.size() > cursor)
            return false;
        cursor -= bytes.size();
        for (size_t i = 0U; i < bytes.size(); ++i)
            req.stackBuf[cursor + i] = bytes[i];
        outVirt = req.stackTopVirt - static_cast<uint64_t>(req.stackBuf.size() - cursor);
        return true;
    }

    /// @brief Push the 16-byte `AT_RANDOM` entropy seed onto the stack buffer.
    /// @param req Stack build request carrying optional caller entropy.
    /// @param cursor In-out byte offset from the start of `req.stackBuf`.
    /// @param outRandomVirt Output Ring-3 virtual address of the copied seed.
    /// @return True when the 16-byte seed fitted inside `req.stackBuf`.
    static bool pushRandomSeed(const UserStackRequest& req, size_t& cursor, uint64_t& outRandomVirt) noexcept
    {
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
        if (req.randomBytes.size() >= sizeof(randomSeed)) {
            for (size_t i = 0U; i < sizeof(randomSeed); ++i)
                randomSeed[i] = req.randomBytes[i];
        }
        return pushRaw(
            req, victorios::types::Span<const uint8_t>(randomSeed, sizeof(randomSeed)), cursor, outRandomVirt);
    }

    /// @brief Push a list of null-terminated strings in reverse order and record their virtual addresses.
    /// @param req Stack build request.
    /// @param list Ordered string views to push.
    /// @param cursor In-out byte offset from the start of `req.stackBuf`.
    /// @param outVirt Output array holding virtual pointers matching `list`.
    /// @return True when all strings fitted inside `req.stackBuf`.
    static bool pushStringList(const UserStackRequest& req,
        victorios::types::Span<const victorios::types::StringView> list, size_t& cursor,
        uint64_t (&outVirt)[kMaxArgs]) noexcept
    {
        for (size_t i = list.size(); i > 0U; --i) {
            const victorios::types::StringView s = list[i - 1U];
            const size_t total                   = s.size() + 1U;
            if (total > cursor)
                return false;
            cursor -= total;
            for (size_t j = 0U; j < s.size(); ++j)
                req.stackBuf[cursor + j] = static_cast<uint8_t>(s[j]);
            req.stackBuf[cursor + s.size()] = 0U;
            outVirt[i - 1U]                 = req.stackTopVirt - static_cast<uint64_t>(req.stackBuf.size() - cursor);
        }
        return true;
    }

    /// @brief Check whether `auxv` already contains a `kAtRandom` entry.
    /// @param auxv Auxiliary vector entries.
    /// @return True when `kAtRandom` is present.
    static bool containsRandomAux(victorios::types::Span<const AuxEntry> auxv) noexcept
    {
        for (size_t i = 0U; i < auxv.size(); ++i) {
            if (auxv[i].type == kAtRandom)
                return true;
        }
        return false;
    }

    /// @brief Align and reserve space below `cursor` for `argc`, `argv`, `envp`, and `auxv` tables.
    /// @param req Stack build request.
    /// @param hasRandomAux True when `req.auxv` already supplies `kAtRandom`.
    /// @param cursor Current string cursor aligned down to 16 bytes.
    /// @param outTableCursor Output 16-byte-aligned start offset of the pointer table.
    /// @return True when the table fitted below `cursor`.
    static bool reservePointerTable(
        const UserStackRequest& req, bool hasRandomAux, size_t& cursor, size_t& outTableCursor) noexcept
    {
        const size_t extraRandomPairs = hasRandomAux ? 0U : 1U;
        const size_t qwordCount
            = 1U + req.argv.size() + 1U + req.envp.size() + 1U + (req.auxv.size() + extraRandomPairs + 1U) * 2U;
        cursor                  = cursor & ~0xFULL;
        const size_t tableBytes = qwordCount * sizeof(uint64_t);
        if (tableBytes > cursor)
            return false;
        outTableCursor = (cursor - tableBytes) & ~0xFULL;
        return true;
    }

    /// @brief Precomputed pointer-table addresses and alignment offset.
    /// @satisfies VICTORIOS-ELF-001-09
    struct PointerTableLayout {
        /// @brief Recorded virtual addresses of `argv` strings.
        const uint64_t (&argvVirt)[kMaxArgs];
        /// @brief Recorded virtual addresses of `envp` strings.
        const uint64_t (&envpVirt)[kMaxArgs];
        /// @brief Virtual address of the 16-byte `AT_RANDOM` seed.
        uint64_t randomVirt;
        /// @brief True when `req.auxv` already supplies `kAtRandom`.
        bool hasRandomAux;
        /// @brief 16-byte-aligned offset where the table begins.
        size_t tableCursor;
    };

    /// @brief Emit `argc`, `argv`, `envp`, and `auxv` qwords at `layout.tableCursor`.
    /// @param req Stack build request.
    /// @param layout Precomputed virtual pointer arrays and table offset.
    static void writePointerTable(const UserStackRequest& req, const PointerTableLayout& layout) noexcept
    {
        size_t slot           = 0U;
        uint64_t* const table = static_cast<uint64_t*>(static_cast<void*>(req.stackBuf.data() + layout.tableCursor));
        table[slot++]         = static_cast<uint64_t>(req.argv.size());
        for (size_t i = 0U; i < req.argv.size(); ++i)
            table[slot++] = layout.argvVirt[i];
        table[slot++] = 0ULL;
        for (size_t i = 0U; i < req.envp.size(); ++i)
            table[slot++] = layout.envpVirt[i];
        table[slot++] = 0ULL;
        for (size_t i = 0U; i < req.auxv.size(); ++i) {
            table[slot++] = req.auxv[i].type;
            table[slot++] = req.auxv[i].value;
        }
        if (!layout.hasRandomAux) {
            table[slot++] = kAtRandom;
            table[slot++] = layout.randomVirt;
        }
        table[slot++] = kAtNull;
        table[slot++] = 0ULL;
    }
};

} // namespace victorios::elf
