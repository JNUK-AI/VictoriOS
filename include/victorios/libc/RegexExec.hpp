#pragma once

#include "victorios/libc/RegexCompile.hpp"
#include "victorios/libc/StringOps.hpp"

#include <stddef.h>
#include <stdint.h>

/// @brief Freestanding non-deterministic finite automaton regex executor.
namespace victorios::libc {

/// @brief Internal Non-Deterministic Finite Automaton (`NFA`) compiler and execution helpers.
namespace detail {

/// @brief Maximum instructions in a compiled iterative `NFA` program.
inline constexpr size_t kMaxNfaInsts = 512U;
/// @brief Maximum 64-bit words required for a `kMaxNfaInsts` bitset.
inline constexpr size_t kNfaBitWords = (kMaxNfaInsts + 63U) / 64U;
/// @brief Maximum active threads retained by the bounded iterative Pike `VM`.
inline constexpr size_t kMaxPikeThreads = 16U;

/// @brief Instruction opcodes for the iterative `NFA` engine.
/// @satisfies POSIX-2024-STR-001-19
enum class NfaOp : uint8_t {
    /// @brief Accepting match state.
    Match = 0U,
    /// @brief Epsilon branch splitting to `out1` (preferred) then `out2`.
    Split = 1U,
    /// @brief Unconditional epsilon jump to `out1`.
    Jmp = 2U,
    /// @brief Beginning-of-line anchor (`^`).
    Bol = 3U,
    /// @brief End-of-line anchor (`$`).
    Eol = 4U,
    /// @brief Wildcard single-byte transition (`.`).
    Any = 5U,
    /// @brief Single literal byte transition.
    Literal = 6U,
    /// @brief Character-class bitmap transition.
    Class = 7U,
    /// @brief Record current input offset into capture slot `data`.
    Save = 8U
};

/// @brief Compact bytecode instruction for the iterative `NFA` engine.
/// @satisfies POSIX-2024-STR-001-19
struct NfaInst {
    /// @brief Instruction opcode.
    NfaOp op { NfaOp::Match };
    /// @brief Literal byte, class index, or capture slot index.
    uint8_t data { 0U };
    /// @brief Primary successor instruction index.
    int16_t out1 { static_cast<short>(-1) };
    /// @brief Secondary successor instruction index (`Split` only).
    int16_t out2 { static_cast<short>(-1) };
};

/// @brief Compiled iterative `NFA` instruction array.
/// @satisfies POSIX-2024-STR-001-19
struct NfaProgram {
    /// @brief Instruction storage.
    NfaInst insts[kMaxNfaInsts] {};
    /// @brief Number of emitted instructions.
    size_t count { 0U };
    /// @brief Entry instruction index.
    int16_t startPc { 0 };

    /// @brief Append one instruction to the program.
    /// @param op Opcode.
    /// @param data Literal byte, class index, or capture slot.
    /// @param out1 Primary successor program counter (`PC`).
    /// @param out2 Secondary successor program counter.
    /// @return Emitted instruction index, or `-1` on capacity overflow.
    int16_t emit(NfaOp op, uint8_t data, int16_t out1, int16_t out2 = static_cast<short>(-1)) noexcept
    {
        if (count >= kMaxNfaInsts)
            return static_cast<short>(-1);
        const int16_t pc = static_cast<int16_t>(count++);
        insts[pc]        = NfaInst { op, data, out1, out2 };
        return pc;
    }
};

/// @brief Iterative `AST`-to-`NFA` lowering compiler state.
/// @satisfies POSIX-2024-STR-001-19
struct NfaCompiler {
    /// @brief Continuation frame driving iterative AST lowering into bytecode.
    /// @satisfies POSIX-2024-STR-001-19
    struct Frame {
        /// @brief AST node being compiled.
        int16_t node { static_cast<short>(-1) };
        /// @brief Continuation program counter reached after `node` finishes.
        int16_t exitPc { static_cast<short>(-1) };
        /// @brief Result slot index inside `results[]` receiving entry program counter.
        int16_t outSlot { static_cast<short>(-1) };
        /// @brief Compilation phase (`0` enter, `1..3` patch/continue).
        uint8_t phase { 0U };
        /// @brief Auxiliary program counter saved across phases.
        int16_t auxPc { static_cast<short>(-1) };
        /// @brief Auxiliary slot index saved across phases.
        int16_t auxSlot { static_cast<short>(-1) };
        /// @brief Remaining mandatory repeat copies.
        int16_t remMin { 0 };
        /// @brief Remaining optional repeat copies (`-1` unbounded).
        int16_t remOpt { 0 };
    };

    /// @brief Source AST program.
    const RegexProgram& prog;
    /// @brief Output `NFA` program.
    NfaProgram& out;
    /// @brief Continuation frame stack.
    Frame stack[192] {};
    /// @brief Slot array storing compiled entry PCs.
    int16_t results[192] {};
    /// @brief Active stack depth.
    size_t sp { 0U };
    /// @brief Allocated result slot count.
    size_t rp { 0U };

    /// @brief Push one lowering frame onto `stack`.
    /// @param f Frame to push.
    /// @return True when space remained.
    bool pushFrame(const Frame& f) noexcept
    {
        if (sp >= 192U)
            return false;
        stack[sp++] = f;
        return true;
    }

    /// @brief Allocate one result slot index in `results`.
    /// @return Slot index, or `-1` on overflow.
    int16_t allocResult() noexcept
    {
        if (rp >= 192U)
            return static_cast<short>(-1);
        const int16_t idx = static_cast<int16_t>(rp++);
        results[idx]      = static_cast<short>(-1);
        return idx;
    }

    /// @brief Emit one leaf `NFA` instruction for anchors, wildcards, literals, or classes.
    /// @param f Active frame.
    /// @param n Source AST node.
    /// @return True on success.
    bool stepLeaf(Frame& f, const RegexNode& n) noexcept
    {
        const NfaOp op   = (n.op == RegexOp::Bol) ? NfaOp::Bol
            : (n.op == RegexOp::Eol)              ? NfaOp::Eol
            : (n.op == RegexOp::Any)              ? NfaOp::Any
            : (n.op == RegexOp::Literal)          ? NfaOp::Literal
                                                  : NfaOp::Class;
        const int16_t pc = out.emit(op, n.data, f.exitPc, static_cast<short>(-1));
        if (pc < 0)
            return false;
        results[f.outSlot] = pc;
        --sp;
        return true;
    }

    /// @brief Lower a `RegexOp::Concat` node.
    /// @param f Active frame.
    /// @param n Source AST node.
    /// @return True on success.
    bool stepConcat(Frame& f, const RegexNode& n) noexcept
    {
        if (f.phase == 0U) {
            const int16_t rSlot = allocResult();
            if (rSlot < 0)
                return false;
            f.phase   = 1U;
            f.auxSlot = rSlot;
            return pushFrame(Frame { n.right, f.exitPc, rSlot, 0U, -1, -1, 0, 0 });
        }
        const int16_t rEntry  = results[f.auxSlot];
        const int16_t outSlot = f.outSlot;
        --sp;
        return pushFrame(Frame { n.left, rEntry, outSlot, 0U, -1, -1, 0, 0 });
    }

    /// @brief Lower a `RegexOp::Alt` node.
    /// @param f Active frame.
    /// @param n Source AST node.
    /// @return True on success.
    bool stepAlt(Frame& f, const RegexNode& n) noexcept
    {
        if (f.phase == 0U) {
            const int16_t splitPc = out.emit(NfaOp::Split, 0U, static_cast<short>(-1), static_cast<short>(-1));
            const int16_t lSlot   = allocResult();
            const int16_t rSlot   = allocResult();
            if ((splitPc < 0) || (lSlot < 0) || (rSlot < 0))
                return false;
            f.phase   = 1U;
            f.auxPc   = splitPc;
            f.auxSlot = lSlot;
            f.remMin  = rSlot;
            return pushFrame(Frame { n.left, f.exitPc, lSlot, 0U, -1, -1, 0, 0 })
                && pushFrame(Frame { n.right, f.exitPc, rSlot, 0U, -1, -1, 0, 0 });
        }
        out.insts[f.auxPc].out1 = results[f.auxSlot];
        out.insts[f.auxPc].out2 = results[f.remMin];
        results[f.outSlot]      = f.auxPc;
        --sp;
        return true;
    }

    /// @brief Lower a `RegexOp::Group` node with optional `Save` markers.
    /// @param f Active frame.
    /// @param n Source AST node.
    /// @return True on success.
    bool stepGroup(Frame& f, const RegexNode& n) noexcept
    {
        const size_t gid = static_cast<size_t>(n.minCount);
        if (f.phase == 0U) {
            int16_t closePc = f.exitPc;
            if (gid < kMaxRegexGroups) {
                closePc = out.emit(NfaOp::Save, static_cast<uint8_t>(gid * 2U + 1U), f.exitPc, static_cast<short>(-1));
                if (closePc < 0)
                    return false;
            }
            const int16_t inSlot = allocResult();
            if (inSlot < 0)
                return false;
            f.phase   = 1U;
            f.auxSlot = inSlot;
            return pushFrame(Frame { n.left, closePc, inSlot, 0U, -1, -1, 0, 0 });
        }
        int16_t entryPc = results[f.auxSlot];
        if (gid < kMaxRegexGroups) {
            entryPc = out.emit(NfaOp::Save, static_cast<uint8_t>(gid * 2U), entryPc, static_cast<short>(-1));
            if (entryPc < 0)
                return false;
        }
        results[f.outSlot] = entryPc;
        --sp;
        return true;
    }

    /// @brief Lower one phase of a `RegexOp::Repeat` node.
    /// @param f Active frame.
    /// @param n Source AST node.
    /// @return True on success.
    bool stepRepeat(Frame& f, const RegexNode& n) noexcept
    {
        if (f.phase == 0U) {
            f.remMin = n.minCount;
            f.remOpt = static_cast<short>((n.maxCount < 0) ? -1 : static_cast<int16_t>(n.maxCount - n.minCount));
            f.auxPc  = f.exitPc;
            f.phase  = 1U;
        }
        if (f.phase == 2U) {
            out.insts[f.auxPc].out1 = results[f.auxSlot];
            f.phase                 = 1U;
            return true;
        }
        if (f.phase == 3U) {
            f.auxPc = results[f.auxSlot];
            f.phase = 1U;
            return true;
        }
        if (f.remOpt != 0) {
            const int16_t splitPc = out.emit(NfaOp::Split, 0U, static_cast<short>(-1), f.auxPc);
            const int16_t inSlot  = allocResult();
            if ((splitPc < 0) || (inSlot < 0))
                return false;
            const int16_t childExit = (f.remOpt < 0) ? splitPc : f.auxPc;
            f.remOpt                = static_cast<short>((f.remOpt < 0) ? 0 : static_cast<int16_t>(f.remOpt - 1));
            f.auxSlot               = inSlot;
            f.auxPc                 = splitPc;
            f.phase                 = 2U;
            return pushFrame(Frame { n.left, childExit, inSlot, 0U, -1, -1, 0, 0 });
        }
        if (f.remMin > 0) {
            const int16_t inSlot = allocResult();
            if (inSlot < 0)
                return false;
            --f.remMin;
            f.auxSlot = inSlot;
            f.phase   = 3U;
            return pushFrame(Frame { n.left, f.auxPc, inSlot, 0U, -1, -1, 0, 0 });
        }
        results[f.outSlot] = f.auxPc;
        --sp;
        return true;
    }

    /// @brief Dispatch the top frame on `stack`.
    /// @return True on success.
    bool stepTop() noexcept
    {
        Frame& f = stack[sp - 1U];
        if (f.node < 0) {
            results[f.outSlot] = f.exitPc;
            --sp;
            return true;
        }
        const RegexNode& n = prog.nodes[f.node];
        if (n.op == RegexOp::Empty) {
            results[f.outSlot] = f.exitPc;
            --sp;
            return true;
        }
        if (n.op == RegexOp::Concat)
            return stepConcat(f, n);
        if (n.op == RegexOp::Alt)
            return stepAlt(f, n);
        if (n.op == RegexOp::Group)
            return stepGroup(f, n);
        if (n.op == RegexOp::Repeat)
            return stepRepeat(f, n);
        return stepLeaf(f, n);
    }
};

/// @brief Compile `RegexProgram` AST into an iterative Non-Deterministic Finite Automaton (`NFA`) program.
/// @param prog Source compiled AST program.
/// @param out Output `NfaProgram`.
/// @return True when compilation succeeded within `kMaxNfaInsts`.
/// @satisfies POSIX-2024-STR-001-19
inline bool compileNfa(const RegexProgram& prog, NfaProgram& out) noexcept
{
    out.count = 0U;
    if (prog.root < 0)
        return false;
    const int16_t matchPc = out.emit(NfaOp::Match, 0U, static_cast<short>(-1), static_cast<short>(-1));
    if (matchPc < 0)
        return false;
    NfaCompiler compiler { prog, out };
    const int16_t rootSlot = compiler.allocResult();
    if ((rootSlot < 0) || !compiler.pushFrame(NfaCompiler::Frame { prog.root, matchPc, rootSlot, 0U, -1, -1, 0, 0 }))
        return false;
    while (compiler.sp > 0U) {
        if (!compiler.stepTop())
            return false;
    }
    out.startPc = compiler.results[rootSlot];
    return out.startPc >= 0;
}

/// @brief Shared immutable context for NFA execution engines.
/// @satisfies POSIX-2024-STR-001-19
struct NfaExecCtx {
    /// @brief Compiled AST holding character classes and flags.
    const RegexProgram& prog;
    /// @brief Compiled NFA bytecode.
    const NfaProgram& nfa;
    /// @brief Input text buffer.
    const char* text { nullptr };
    /// @brief Input text byte length.
    size_t len { 0U };
    /// @brief Execution flags (`kRegNot*`).
    int eflags { 0 };
};

/// @brief Test whether a single input byte matches a consuming `NFA` instruction.
/// @param prog Compiled AST holding character classes and flags.
/// @param inst Consuming `NFA` instruction.
/// @param ch Input byte value.
/// @return True when `ch` satisfies `inst`.
/// @satisfies POSIX-2024-STR-001-19
inline bool nfaByteMatches(const RegexProgram& prog, const NfaInst& inst, unsigned char ch) noexcept
{
    const bool icase = (static_cast<unsigned int>(prog.cflags) & static_cast<unsigned int>(kRegIcase)) != 0;
    const bool nl    = (static_cast<unsigned int>(prog.cflags) & static_cast<unsigned int>(kRegNewline)) != 0;
    switch (inst.op) {
    case NfaOp::Any:
        return !nl || (ch != '\n');
    case NfaOp::Literal:
        return charsEqual(static_cast<char>(ch), static_cast<char>(inst.data), icase);
    case NfaOp::Class: {
        if (nl && (ch == '\n'))
            return false;
        if (inst.data >= kMaxRegexClasses)
            return false;
        const unsigned char testCh = icase ? static_cast<unsigned char>(toLowerAscii(static_cast<char>(ch))) : ch;
        return prog.classes[inst.data].test(ch) || (icase && prog.classes[inst.data].test(testCh));
    }
    default:
        return false;
    }
}

/// @brief Check whether a `Bol` or `Eol` anchor matches at byte offset `pos`.
/// @param op Anchor opcode (`Bol` or `Eol`).
/// @param ctx Immutable NFA execution context.
/// @param pos Current byte offset.
/// @return True when the anchor condition holds.
/// @satisfies POSIX-2024-STR-001-19
inline bool nfaAnchorMatches(NfaOp op, const NfaExecCtx& ctx, size_t pos) noexcept
{
    const bool nl = (static_cast<unsigned int>(ctx.prog.cflags) & static_cast<unsigned int>(kRegNewline)) != 0;
    if (op == NfaOp::Bol)
        return ((pos == 0U) && ((static_cast<unsigned int>(ctx.eflags) & static_cast<unsigned int>(kRegNotBol)) == 0))
            || (nl && (pos > 0U) && (ctx.text[pos - 1U] == '\n'));
    return ((pos == ctx.len) && ((static_cast<unsigned int>(ctx.eflags) & static_cast<unsigned int>(kRegNotEol)) == 0))
        || (nl && (pos < ctx.len) && (ctx.text[pos] == '\n'));
}

/// @brief Push one valid PC onto a bounded work stack.
/// @param stack Work stack array.
/// @param sp Active stack depth; incremented when pushed.
/// @param cap Capacity of `stack`.
/// @param pc Candidate program counter.
/// @satisfies POSIX-2024-STR-001-19
inline void pushWorkPc(int16_t* stack, size_t& sp, size_t cap, int16_t pc) noexcept
{
    if ((pc >= 0) && (sp < cap))
        stack[sp++] = pc;
}

/// @brief Expand epsilon closure from `seedPc` into bitset `set` at offset `pos`.
/// @param ctx Immutable NFA execution context.
/// @param set Target bitset of `kNfaBitWords` words.
/// @param seedPc Entry PC to expand.
/// @param pos Current byte offset for anchor evaluation.
/// @satisfies POSIX-2024-STR-001-38
// misra-cpp23-exempt: MISRA-M23-020 (constexpr-cpp23) - mutates set through pointer, reference, or compound operator
inline void thompsonAddClosure(const NfaExecCtx& ctx, uint64_t* set, int16_t seedPc, size_t pos) noexcept
{
    int16_t work[64] {};
    size_t wsp = 0U;
    if ((seedPc >= 0) && (static_cast<size_t>(seedPc) < ctx.nfa.count))
        work[wsp++] = seedPc;
    while (wsp > 0U) {
        const int16_t pc   = work[--wsp];
        const size_t word  = static_cast<size_t>(pc) >> 6U;
        const uint64_t bit = 1ULL << (static_cast<size_t>(pc) & 63U);
        if ((set[word] & bit) != 0ULL)
            continue;
        set[word] |= bit;
        const NfaInst& inst = ctx.nfa.insts[pc];
        if (inst.op == NfaOp::Split) {
            pushWorkPc(work, wsp, 64U, inst.out2);
            pushWorkPc(work, wsp, 64U, inst.out1);
        } else if ((inst.op == NfaOp::Jmp) || (inst.op == NfaOp::Save)) {
            pushWorkPc(work, wsp, 64U, inst.out1);
        } else if (((inst.op == NfaOp::Bol) || (inst.op == NfaOp::Eol)) && nfaAnchorMatches(inst.op, ctx, pos)) {
            pushWorkPc(work, wsp, 64U, inst.out1);
        }
        // else: intentionally unhandled
    }
}

/// @brief Advance Thompson active bitset `cur` by one byte `ch` into `nxt`.
/// @param ctx Immutable NFA execution context.
/// @param cur Active state bitset.
/// @param nxt Output next state bitset.
/// @param pos Current byte offset.
/// @return True when at least one state transitioned.
/// @satisfies POSIX-2024-STR-001-38
inline bool thompsonStepByte(const NfaExecCtx& ctx, const uint64_t* cur, uint64_t* nxt, size_t pos) noexcept
{
    for (size_t w = 0U; w < kNfaBitWords; ++w)
        nxt[w] = 0ULL;
    const unsigned char ch = static_cast<unsigned char>(ctx.text[pos]);
    bool anyActive         = false;
    for (size_t w = 0U; w < kNfaBitWords; ++w) {
        uint64_t bits = cur[w];
        while (bits != 0ULL) {
            const unsigned b = static_cast<unsigned>(__builtin_ctzll(bits));
            bits &= bits - 1ULL;
            const size_t pc = (w << 6U) + b;
            if ((pc < ctx.nfa.count) && nfaByteMatches(ctx.prog, ctx.nfa.insts[pc], ch)) {
                thompsonAddClosure(ctx, nxt, ctx.nfa.insts[pc].out1, pos + 1U);
                anyActive = true;
            }
        }
    }
    return anyActive;
}

/// @brief Execute linear-time bitset Thompson `NFA` starting at `startPos`.
/// @param ctx Immutable NFA execution context.
/// @param startPos Starting offset.
/// @param outEnd Output longest match end offset.
/// @return True when a match starting at `startPos` exists.
/// @satisfies POSIX-2024-STR-001-38
inline bool execThompsonAt(const NfaExecCtx& ctx, size_t startPos, size_t& outEnd) noexcept
{
    uint64_t cur[kNfaBitWords] {};
    uint64_t nxt[kNfaBitWords] {};
    bool matched = false;
    thompsonAddClosure(ctx, cur, ctx.nfa.startPc, startPos);
    for (size_t pos = startPos; pos <= ctx.len; ++pos) {
        if ((cur[0] & 1ULL) != 0ULL) {
            matched = true;
            outEnd  = pos;
        }
        if ((pos == ctx.len) || !thompsonStepByte(ctx, cur, nxt, pos))
            break;
        for (size_t w = 0U; w < kNfaBitWords; ++w)
            cur[w] = nxt[w];
    }
    return matched;
}

/// @brief Active thread state for the bounded iterative Pike `VM`.
/// @satisfies POSIX-2024-STR-001-38
struct PikeThread {
    /// @brief Current instruction program counter.
    int16_t pc { 0 };
    /// @brief Captured start and end offsets for each subexpression.
    int32_t sub[kMaxRegexGroups * 2U] {};
};

/// @brief Bounded list of active Pike `VM` threads.
/// @satisfies POSIX-2024-STR-001-38
struct PikeList {
    /// @brief Thread storage array.
    PikeThread items[kMaxPikeThreads] {};
    /// @brief Active thread count.
    size_t len { 0U };
};

/// @brief Scratch state for epsilon traversal in `pikeAddThread`.
/// @satisfies POSIX-2024-STR-001-38
struct PikeWorkState {
    /// @brief Pending PC stack.
    int16_t pcStack[32] {};
    /// @brief Active PC stack depth.
    size_t wsp { 0U };
    /// @brief Active capture slot snapshot.
    int32_t subSnap[kMaxRegexGroups * 2U] {};
};

/// @brief Advance one epsilon instruction in `pikeAddThread`, returning true when non-epsilon.
/// @param ctx Immutable NFA execution context.
/// @param inst Current NFA instruction.
/// @param ws Mutable epsilon work state.
/// @param pos Current byte offset.
/// @return True when `inst` is a consuming or match instruction to enqueue.
/// @satisfies POSIX-2024-STR-001-38
inline bool pikeStepEpsilon(const NfaExecCtx& ctx, const NfaInst& inst, PikeWorkState& ws, size_t pos) noexcept
{
    if (inst.op == NfaOp::Split) {
        pushWorkPc(ws.pcStack, ws.wsp, 32U, inst.out2);
        pushWorkPc(ws.pcStack, ws.wsp, 32U, inst.out1);
        return false;
    }
    if (inst.op == NfaOp::Jmp) {
        pushWorkPc(ws.pcStack, ws.wsp, 32U, inst.out1);
        return false;
    }
    if ((inst.op == NfaOp::Bol) || (inst.op == NfaOp::Eol)) {
        if (nfaAnchorMatches(inst.op, ctx, pos))
            pushWorkPc(ws.pcStack, ws.wsp, 32U, inst.out1);
        return false;
    }
    if (inst.op == NfaOp::Save) {
        if (inst.data < kMaxRegexGroups * 2U)
            ws.subSnap[inst.data] = static_cast<int32_t>(pos);
        pushWorkPc(ws.pcStack, ws.wsp, 32U, inst.out1);
        return false;
    }
    return true;
}

/// @brief Expand epsilon transitions from `seed` into `list` at offset `pos`.
/// @param ctx Immutable NFA execution context.
/// @param list Destination thread list.
/// @param visited Per-step visited PC bitset.
/// @param seed Initial thread state.
/// @param pos Current byte offset.
/// @satisfies POSIX-2024-STR-001-38
// misra-cpp23-exempt: MISRA-M23-020 (constexpr-cpp23) - updates visited bitset via helper
inline void pikeAddThread(
    const NfaExecCtx& ctx, PikeList& list, uint64_t* visited, const PikeThread& seed, size_t pos) noexcept
{
    PikeWorkState ws {};
    for (size_t i = 0U; i < kMaxRegexGroups * 2U; ++i)
        ws.subSnap[i] = seed.sub[i];
    if ((seed.pc >= 0) && (static_cast<size_t>(seed.pc) < ctx.nfa.count))
        ws.pcStack[ws.wsp++] = seed.pc;
    while ((ws.wsp > 0U) && (list.len < kMaxPikeThreads)) {
        const int16_t pc   = ws.pcStack[--ws.wsp];
        const size_t word  = static_cast<size_t>(pc) >> 6U;
        const uint64_t bit = 1ULL << (static_cast<size_t>(pc) & 63U);
        if ((visited[word] & bit) != 0ULL)
            continue;
        visited[word] |= bit;
        if (pikeStepEpsilon(ctx, ctx.nfa.insts[pc], ws, pos)) {
            PikeThread& dst = list.items[list.len++];
            dst.pc          = pc;
            for (size_t i = 0U; i < kMaxRegexGroups * 2U; ++i)
                dst.sub[i] = ws.subSnap[i];
        }
    }
}

/// @brief Execute bounded iterative Pike `VM` preserving capture offsets.
/// @param ctx Immutable NFA execution context.
/// @param startPos Starting offset.
/// @param outEnd Output end offset.
/// @param outCaps Output capture slots (`kMaxRegexGroups`).
/// @return True when a match starting at `startPos` exists.
/// @satisfies POSIX-2024-STR-001-38
inline bool execPikeAt(
    const NfaExecCtx& ctx, size_t startPos, size_t& outEnd, RegexMatch outCaps[kMaxRegexGroups]) noexcept
{
    PikeList cur {};
    PikeList nxt {};
    uint64_t visited[kNfaBitWords] {};
    PikeThread init {};
    init.pc = ctx.nfa.startPc;
    for (size_t i = 0U; i < kMaxRegexGroups * 2U; ++i)
        init.sub[i] = -1;
    pikeAddThread(ctx, cur, visited, init, startPos);

    bool matched = false;
    for (size_t pos = startPos; (pos <= ctx.len) && (cur.len > 0U); ++pos) {
        nxt.len = 0U;
        for (size_t w = 0U; w < kNfaBitWords; ++w)
            visited[w] = 0ULL;
        const unsigned char ch
            = static_cast<unsigned char>((pos < ctx.len) ? static_cast<unsigned char>(ctx.text[pos]) : 0U);
        for (size_t t = 0U; t < cur.len; ++t) {
            const NfaInst& inst = ctx.nfa.insts[cur.items[t].pc];
            if (inst.op == NfaOp::Match) {
                matched = true;
                outEnd  = pos;
                for (size_t g = 0U; g < kMaxRegexGroups; ++g) {
                    outCaps[g].rmSo = cur.items[t].sub[g * 2U];
                    outCaps[g].rmEo = cur.items[t].sub[g * 2U + 1U];
                }
                break;
            }
            if ((pos < ctx.len) && nfaByteMatches(ctx.prog, inst, ch)) {
                PikeThread nextSeed = cur.items[t];
                nextSeed.pc         = inst.out1;
                pikeAddThread(ctx, nxt, visited, nextSeed, pos + 1U);
            }
        }
        if (pos == ctx.len)
            break;
        cur = nxt;
    }
    return matched;
}

/// @brief Populate caller `pmatch` array from matched offsets and capture slots.
/// @param start Match start offset.
/// @param endPos Match end offset.
/// @param caps Captured subexpression array.
/// @param nmatch Number of entries in `pmatch`.
/// @param pmatch Caller match array.
/// @satisfies POSIX-2024-STR-001-38
inline void fillRegexMatches(
    size_t start, size_t endPos, const RegexMatch* caps, size_t nmatch, RegexMatch* pmatch) noexcept
{
    if ((pmatch == nullptr) || (nmatch == 0U))
        return;
    pmatch[0].rmSo = static_cast<int64_t>(start);
    pmatch[0].rmEo = static_cast<int64_t>(endPos);
    for (size_t i = 1U; i < nmatch; ++i)
        pmatch[i] = (i < kMaxRegexGroups) ? caps[i] : RegexMatch { -1, -1 };
}

} // namespace detail

/// @brief Compile `POSIX` `BRE` or `ERE` `pattern` into `prog`.
/// @param prog Output compiled `RegexProgram`.
/// @param pattern Null-terminated regular expression string.
/// @param cflags Compilation flags (`kReg*`).
/// @param utf8 True when the active locale is `UTF-8`; invalid byte sequences fail.
/// @return Zero on success, or `kRegBadPat` on error.
/// @satisfies POSIX-2024-STR-001-39
inline int compileRegex(RegexProgram& prog, const char* pattern, int cflags, bool utf8 = false) noexcept
{
    if (pattern == nullptr)
        return kRegBadPat;
    prog.nodeCount  = 0U;
    prog.classCount = 0U;
    prog.root       = static_cast<short>(-1);
    prog.subCount   = 0U;
    prog.cflags     = cflags;
    detail::RegexParser parser { prog, pattern,
        (static_cast<unsigned int>(cflags) & static_cast<unsigned int>(kRegExtended)) != 0,
        (static_cast<unsigned int>(cflags) & static_cast<unsigned int>(kRegIcase)) != 0, utf8, 0, false };
    prog.root = parser.parseAlt();
    if (parser.error || (*parser.p != '\0'))
        return kRegBadPat;
    detail::NfaProgram nfa {};
    if (!detail::compileNfa(prog, nfa))
        return kRegBadPat;
    return 0;
}

/// @brief Execute compiled `prog` against `text` and fill `pmatch` offsets.
/// @param prog Compiled `RegexProgram`.
/// @param text Null-terminated input string.
/// @param nmatch Number of entries in `pmatch`.
/// @param pmatch Optional array receiving match offsets.
/// @param eflags Execution flags (`kRegNot*`).
/// @return Zero on match, or `kRegNoMatch` when absent.
/// @satisfies POSIX-2024-STR-001-39
inline int execRegex(const RegexProgram& prog, const char* text, size_t nmatch, RegexMatch* pmatch, int eflags) noexcept
{
    if ((text == nullptr) || (prog.root < 0))
        return kRegNoMatch;
    detail::NfaProgram nfa {};
    if (!detail::compileNfa(prog, nfa))
        return kRegNoMatch;
    const size_t textLen = strLen(text);
    const detail::NfaExecCtx ctx { prog, nfa, text, textLen, eflags };
    const bool needCaps = ((static_cast<unsigned int>(prog.cflags) & static_cast<unsigned int>(kRegNosub)) == 0)
        && (pmatch != nullptr) && (nmatch > 1U) && (prog.subCount > 0U);
    for (size_t start = 0U; start <= textLen; ++start) {
        size_t endPos = start;
        RegexMatch caps[kMaxRegexGroups] {};
        const bool hit
            = needCaps ? detail::execPikeAt(ctx, start, endPos, caps) : detail::execThompsonAt(ctx, start, endPos);
        if (hit) {
            if ((static_cast<unsigned int>(prog.cflags) & static_cast<unsigned int>(kRegNosub)) == 0)
                detail::fillRegexMatches(start, endPos, caps, nmatch, pmatch);
            return 0;
        }
    }
    return kRegNoMatch;
}

} // namespace victorios::libc
