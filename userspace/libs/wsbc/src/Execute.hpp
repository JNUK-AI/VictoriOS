#pragma once
#include "Boundary.hpp"
/// Warspite instruction dispatch.
namespace wsbc {
/// @brief Apply a unary instruction or discard the top operand.
/// @satisfies VICTORIOS-WSBC-140
/// @param mod Verified module.
/// @param ins Current instruction.
/// @param stack Operand stack.
inline void applyUnary(const BcModule& mod, const BcInstr& ins, std::vector<VmValue>& stack)
{
    if (ins.op == 3U) {
        stack.pop_back();
        return;
    }
    if (ins.op == 10U) {
        VmStorage storage { stack.back().storage() };
        std::get<1>(storage) = static_cast<std::int64_t>(std::get<1>(storage) == 0);
        stack.back()         = VmValue { std::move(storage) };
        return;
    }
    const std::string& tn { mod.types[ins.a].first };
    if (ins.op == 9U) {
        VmStorage storage { stack.back().storage() };
        std::get<2>(storage) = (tn == "f64") ? vmF64Op(9U, std::get<2>(storage), 0.0) : std::get<2>(storage);
        std::get<1>(storage) = (tn == "f64")
            ? std::get<1>(storage)
            : ((tn == "int") ? vmI32Op(9U, static_cast<std::int32_t>(std::get<1>(storage)), 0)
                             : vmI64Op(9U, std::get<1>(storage), 0));
        VmValue replacement { std::move(storage) };
        stack.back() = std::move(replacement);
        return;
    }
}

/// @brief Apply one discard, unary, binary, or relational opcode on stack.
/// @satisfies VICTORIOS-WSBC-140
/// @param mod Verified module.
/// @param budgetLeft Budget left.
/// @param ins Current instruction.
/// @param stack Stack.
inline void vmExecAluOp(const BcModule& mod, std::int64_t& budgetLeft, const BcInstr& ins, std::vector<VmValue>& stack)
{
    if (ins.op <= 10U) {
        applyUnary(mod, ins, stack);
        return;
    }
    const std::string& tn { mod.types[ins.a].first };
    const VmValue b { std::move(stack.back()) };
    stack.pop_back();
    VmValue a { std::move(stack.back()) };
    stack.pop_back();
    if (ins.op >= 20U) {
        const bool eq { vmEq(budgetLeft, a, b) };
        stack.push_back(VmValue { VmStorage { 3, static_cast<std::int64_t>((ins.op == 20U) == eq), 0.0, {}, {}, {} } });
        return;
    }
    if (ins.op >= 16U) {
        const bool fCmp[4] { std::get<2>(a.storage()) < std::get<2>(b.storage()),
            std::get<2>(a.storage()) <= std::get<2>(b.storage()), std::get<2>(a.storage()) > std::get<2>(b.storage()),
            std::get<2>(a.storage()) >= std::get<2>(b.storage()) };
        const bool cmp { (tn == "f64") ? fCmp[ins.op - 16U]
                                       : vmIntCmp(ins.op, std::get<1>(a.storage()), std::get<1>(b.storage())) };
        stack.push_back(VmValue { VmStorage { 3, static_cast<std::int64_t>(cmp), 0.0, {}, {}, {} } });
        return;
    }
    VmStorage storage { a.storage() };
    if (tn == "f64") {
        std::get<2>(storage) = vmF64Op(ins.op, std::get<2>(storage), std::get<2>(b.storage()));
    } else if (tn == "int") {
        std::get<1>(storage) = vmI32Op(ins.op, static_cast<std::int32_t>(std::get<1>(storage)),
            static_cast<std::int32_t>(std::get<1>(b.storage())));
    } else {
        std::get<1>(storage) = vmI64Op(ins.op, std::get<1>(storage), std::get<1>(b.storage()));
    }
    stack.push_back(VmValue { std::move(storage) });
}

/// @brief Construct one sum-type variant value on the operand stack.
/// @satisfies VICTORIOS-WSBC-140
/// @param mod Verified module.
/// @param budgetLeft Remaining allowance.
/// @param ins Current instruction.
/// @param stack Stack.
inline void vmPushVariant(
    const BcModule& mod, std::int64_t& budgetLeft, const BcInstr& ins, std::vector<VmValue>& stack)
{
    const std::string& tn { mod.types[ins.a].first };
    VmStorage storage { 8, 0, 0.0, {}, {}, {} };
    bool hp { false };
    if (tn.starts_with("Option<")) {
        hp                   = (ins.b == 1U);
        std::get<3>(storage) = hp ? u"Some" : u"None";
    } else if (tn.starts_with("Result<")) {
        hp                   = true;
        std::get<3>(storage) = (ins.b == 0U) ? u"Ok" : u"Err";
    } else {
        const std::pair<std::string, std::uint32_t>& v { std::get<2>(*vmFindTypeDecl(mod, tn))[ins.b] };
        std::get<3>(storage).assign(v.first.begin(), v.first.end());
        hp = (v.second != 0xFFFFFFFFU);
    }
    std::get<1>(storage)
        = static_cast<std::int64_t>((static_cast<std::uint64_t>(hp) << 32U) | static_cast<std::uint64_t>(ins.b));
    if (hp) {
        vmCharge(budgetLeft);
        std::get<5>(storage).push_back(std::move(stack.back()));
        stack.pop_back();
    }
    stack.push_back(VmValue { std::move(storage) });
}

/// @brief Build a list or record from the operand stack.
/// @satisfies VICTORIOS-WSBC-140
/// @param budgetLeft Remaining allowance.
/// @param ins Constructor instruction.
/// @param stack Operand stack.
inline void buildSequence(std::int64_t& budgetLeft, const BcInstr& ins, std::vector<VmValue>& stack)
{
    vmChargeN(budgetLeft, static_cast<std::uint64_t>(ins.b));
    VmStorage storage { 6 + static_cast<int>(ins.op == 27U), 0, 0.0, {}, {}, {} };
    std::get<5>(storage).resize(ins.b);
    for (std::uint32_t i { ins.b }; i > 0U; --i) {
        std::get<5>(storage)[i - 1U] = std::move(stack.back());
        stack.pop_back();
    }
    stack.push_back(VmValue { std::move(storage) });
}

/// @brief Apply one composite opcode (ids 22 to 31) on stack and locals.
/// @satisfies VICTORIOS-WSBC-140
/// @param mod Verified module.
/// @param budgetLeft Budget left.
/// @param ins Current instruction.
/// @param locals Locals.
/// @param stack Stack.
inline void vmExecCompOp(const BcModule& mod, std::int64_t& budgetLeft, const BcInstr& ins,
    std::vector<VmValue>& locals, std::vector<VmValue>& stack)
{
    if (ins.op == 29U) {
        vmPushVariant(mod, budgetLeft, ins, stack);
        return;
    }
    static const std::set<std::uint8_t> kBuildOps { 22U, 27U };
    if (kBuildOps.contains(ins.op)) {
        buildSequence(budgetLeft, ins, stack);
        return;
    }
    if (ins.op == 25U) {
        const std::int64_t idx { std::get<1>(stack.back().storage()) };
        stack.pop_back();
        const VmValue list { std::move(stack.back()) };
        stack.pop_back();
        if ((static_cast<int>(idx < 0)
                + static_cast<int>(static_cast<std::size_t>(idx) >= std::get<5>(list.storage()).size()))
            != 0) {
            throw std::range_error("range_error");
        }
        stack.push_back(std::get<5>(list.storage())[static_cast<std::size_t>(idx)]);
        return;
    }
    if (ins.op == 31U) {
        const std::uint64_t rb { static_cast<std::uint64_t>(std::get<1>(locals[ins.a].storage())) };
        if ((static_cast<int>((rb & 0xFFFFFFFFULL) != static_cast<std::uint64_t>(ins.b))
                + static_cast<int>((rb >> 32U) == 0ULL))
            != 0) {
            throw std::range_error("range_error");
        }
        stack.push_back(std::get<5>(locals[ins.a].storage())[0U]);
        return;
    }
    if (ins.op == 24U) {
        stack.back() = VmValue { VmStorage {
            0, static_cast<std::int64_t>(std::get<5>(stack.back().storage()).size()), 0.0, {}, {}, {} } };
    } else if (ins.op == 28U) {
        const VmValue rec { std::move(stack.back()) };
        stack.back() = std::get<5>(rec.storage())[ins.b];
    } else if (ins.op == 30U) {
        stack.push_back(VmValue { VmStorage { 3,
            static_cast<std::int64_t>((static_cast<std::uint64_t>(std::get<1>(locals[ins.a].storage())) & 0xFFFFFFFFULL)
                == static_cast<std::uint64_t>(ins.b)),
            0.0, {}, {}, {} } });
    } else {
        stack.push_back(VmValue { VmStorage { 6 + (3 * static_cast<int>(ins.op == 26U)), 0, 0.0, {}, {}, {} } });
    }
}

/// @brief Dispatch one synchronous capability call with two-flag non-reentrancy.
/// @satisfies VICTORIOS-WSBC-128
/// @param mod Verified module.
/// @param state State.
/// @param cap Cap.
/// @param target Target.
/// @param stack Stack.
/// @return Dispatch one synchronous capability call with two-flag non-reentrancy.
inline VmValue vmDispatchCap(const BcModule& mod,
    std::tuple<const BcModule*, bool, bool, std::int64_t,
        std::vector<std::tuple<std::string, std::string, std::vector<HostValue>, std::string, HostValue>>>& state,
    const HostCap& cap, std::pair<std::uint32_t, std::uint32_t> target, std::vector<VmValue>& stack)
{
    const std::tuple<std::string, std::vector<std::uint32_t>, std::uint32_t>& opDecl {
        mod.schema.second[target.first].second[target.second]
    };
    const std::size_t arity { std::get<1>(opDecl).size() };
    std::vector<VmValue> rawArgs(arity);
    for (std::size_t i { arity }; i > 0U; --i) {
        rawArgs[i - 1U] = std::move(stack.back());
        stack.pop_back();
    }
    vmCharge(std::get<3>(state));
    std::vector<HostValue> outArgs;
    for (std::size_t i { 0U }; i < arity; ++i) {
        outArgs.push_back(
            cloneHostOutput(mod, std::get<3>(state), mod.types[std::get<1>(opDecl)[i]].first, rawArgs[i]));
    }
    HostValue rawRet;
    bool threw { false };
    try {
        rawRet = cap.cb(std::get<0>(opDecl), outArgs);
    } catch (...) {
        threw = true;
    }
    if (threw || std::get<2>(state)) {
        throw std::runtime_error(std::get<2>(state) ? "reentrant_call" : "capability_trap");
    }
    const VmValue checked { checkHostInput(mod, std::get<3>(state), mod.types[std::get<2>(opDecl)].first, rawRet) };
    std::get<4>(state).emplace_back(std::get<0>(cap.meta), std::get<0>(opDecl), std::move(outArgs), "ok", checked);
    return checked;
}

/// @brief Dispatch a verified intrinsic with its declared arity.
/// @satisfies VICTORIOS-WSBC-140
/// @param left Remaining allowance.
/// @param ins Intrinsic instruction.
/// @param stack Operand stack.
inline void applyIntrinsic(std::int64_t& left, const BcInstr& ins, std::vector<VmValue>& stack)
{
    static const std::uint8_t kArity[48] { 0U, 1U, 3U, 1U, 1U, 1U, 1U, 1U, 1U, 1U, 1U, 1U, 1U, 1U, 1U, 1U, 1U, 2U, 2U,
        2U, 2U, 2U, 3U, 0U, 1U, 1U, 2U, 2U, 1U, 1U, 2U, 3U, 1U, 1U, 1U, 1U, 2U, 2U, 2U, 3U, 1U, 1U, 2U, 2U, 3U, 2U, 1U,
        1U };
    const std::size_t arity { static_cast<std::size_t>(kArity[ins.a]) };
    std::vector<VmValue> args(arity);
    for (std::size_t i { arity }; i > 0U; --i) {
        args[i - 1U] = std::move(stack.back());
        stack.pop_back();
    }
    stack.push_back((ins.a <= 14U)
            ? vmNumericIntrinsic(ins.a, args)
            : ((ins.a <= 22U) ? vmTextOp(left, ins.a, args)
                              : ((ins.a <= 33U) ? vmBytesOp(left, ins.a, args)
                                                : ((ins.a <= 39U) ? vmListOp(left, ins.a, args)
                                                                  : vmMapOp(left, ins.a, args)))));
}

/// @brief Dispatch one intrinsic, module call, or capability call opcode (32 to 34).
/// @satisfies VICTORIOS-WSBC-140
/// @param mod Verified module.
/// @param state State.
/// @param ins Current instruction.
/// @param frames Frames.
inline void vmStepCallOrIntr(const BcModule& mod,
    std::tuple<const BcModule*, bool, bool, std::int64_t,
        std::vector<std::tuple<std::string, std::string, std::vector<HostValue>, std::string, HostValue>>>& state,
    const BcInstr& ins,
    std::vector<std::tuple<std::size_t, std::size_t, std::vector<VmValue>, std::vector<HostCap>, std::vector<VmValue>>>&
        frames)
{
    std::tuple<std::size_t, std::size_t, std::vector<VmValue>, std::vector<HostCap>, std::vector<VmValue>>& fr {
        frames.back()
    };
    std::vector<VmValue>& stack { std::get<4>(fr) };
    if (ins.op == 32U) {
        applyIntrinsic(std::get<3>(state), ins, stack);
        return;
    }
    if (ins.op == 34U) {
        stack.push_back(vmDispatchCap(mod, state, std::get<3>(fr)[ins.a],
            { std::get<3>(mod.funcs[std::get<0>(fr)])[ins.a].first, ins.b }, stack));
        return;
    }
    const std::vector<std::pair<std::uint32_t, std::uint8_t>>& cp { std::get<3>(mod.funcs[ins.a]) };
    std::vector<VmValue> nLoc(cp.size() + std::get<4>(mod.funcs[ins.a]).size());
    std::vector<HostCap> nCap(cp.size());
    std::size_t off { ins.b };
    for (std::size_t i { cp.size() }; i > 0U; --i) {
        if (cp[i - 1U].second == 0U) {
            nLoc[i - 1U] = std::move(stack.back());
            stack.pop_back();
        }
    }
    for (std::size_t i { 0U }; i < cp.size(); ++i) {
        if (cp[i].second != 0U) {
            nCap[i] = std::get<3>(fr)[std::get<5>(mod.funcs[std::get<0>(fr)])[off]];
            off += 1U;
        }
    }
    frames.emplace_back(ins.a, 0U, std::move(nLoc), std::move(nCap), std::vector<VmValue> {});
}

/// @brief Execute verified bytecode frames iteratively on a heap call stack.
/// @satisfies VICTORIOS-WSBC-128
/// @param mod Verified module.
/// @param state State.
/// @param startFn Start fn.
/// @param startLocals Start locals.
/// @param startCaps Start caps.
/// @return Execute verified bytecode frames iteratively on a heap call stack.
inline VmValue vmExecFrames(const BcModule& mod,
    std::tuple<const BcModule*, bool, bool, std::int64_t,
        std::vector<std::tuple<std::string, std::string, std::vector<HostValue>, std::string, HostValue>>>& state,
    std::size_t startFn, std::vector<VmValue> startLocals, std::vector<HostCap> startCaps)
{
    std::vector<std::tuple<std::size_t, std::size_t, std::vector<VmValue>, std::vector<HostCap>, std::vector<VmValue>>>
        frames;
    frames.emplace_back(startFn, 0U, std::move(startLocals), std::move(startCaps), std::vector<VmValue> {});
    for (;;) {
        std::tuple<std::size_t, std::size_t, std::vector<VmValue>, std::vector<HostCap>, std::vector<VmValue>>& fr {
            frames.back()
        };
        std::vector<VmValue>& stack { std::get<4>(fr) };
        const BcInstr ins { std::get<6>(mod.funcs[std::get<0>(fr)])[std::get<1>(fr)] };
        std::get<1>(fr) += 1U;
        if (ins.op == 0U) {
            const std::tuple<std::uint8_t, std::int64_t, std::uint64_t, std::u16string>& k { mod.consts[ins.a] };
            stack.push_back(VmValue { VmStorage { static_cast<int>(std::get<0>(k)), std::get<1>(k),
                std::bit_cast<double>(std::get<2>(k)), std::get<3>(k), {}, {} } });
        } else if (ins.op == 1U) {
            stack.push_back(std::get<2>(fr)[ins.a]);
        } else if (ins.op == 2U) {
            std::get<2>(fr)[ins.a] = std::move(stack.back());
            stack.pop_back();
        } else if (ins.op == 4U) {
            vmCharge(std::get<3>(state));
        } else if (ins.op == 5U) {
            std::get<1>(fr) = static_cast<std::size_t>(ins.a);
        } else if ((static_cast<unsigned>(ins.op) / 2U) == 3U) {
            const bool isZero { std::get<1>(stack.back().storage()) == 0 };
            const bool take { (ins.op == 6U) == isZero };
            stack.pop_back();
            std::get<1>(fr) = (static_cast<std::size_t>(!take) * std::get<1>(fr))
                + (static_cast<std::size_t>(take) * static_cast<std::size_t>(ins.a));
        } else if (ins.op == 8U) {
            VmValue rv { std::move(stack.back()) };
            frames.pop_back();
            if (frames.empty()) {
                return rv;
            }
            std::get<4>(frames.back()).push_back(std::move(rv));
        } else if (ins.op <= 21U) {
            vmExecAluOp(mod, std::get<3>(state), ins, stack);
        } else if (ins.op <= 31U) {
            vmExecCompOp(mod, std::get<3>(state), ins, std::get<2>(fr), stack);
        } else {
            vmStepCallOrIntr(mod, state, ins, frames);
        }
    }
}

/// Execute verified bytecode modules iteratively with non-reentrant dispatch.
/// @satisfies VICTORIOS-WSBC-128
class VmInstance final {
public:
    /// @brief Construct an inactive virtual machine bound to a verified module.
    /// @satisfies VICTORIOS-WSBC-128
    /// @param moduleRef Module ref.
    explicit VmInstance(const BcModule& moduleRef)
        : state { &moduleRef, false, false, 65536, {} }
    {
    }

private:
    /// @brief Bind arguments before entering the first frame.
    /// @satisfies VICTORIOS-WSBC-126
    /// @param fnIdx Function index.
    /// @param positionalArgs Host arguments.
    /// @param capMap Explicit grants.
    /// @return Raw result before boundary checks.
    VmValue execute(std::size_t fnIdx, std::span<const HostValue> positionalArgs, const StringMap<HostCap>& capMap)
    {
        const BcModule& mod { *std::get<0>(state) };
        const std::vector<std::pair<std::uint32_t, std::uint8_t>>& params { std::get<3>(mod.funcs[fnIdx]) };
        if (positionalArgs.size() != params.size()) {
            throw std::runtime_error("argument_count");
        }
        std::vector<VmValue> initLoc(params.size() + std::get<4>(mod.funcs[fnIdx]).size());
        std::vector<HostCap> initCap(params.size());
        for (std::size_t i { 0U }; i < params.size(); ++i) {
            if (params[i].second == 0U) {
                initLoc[i]
                    = checkHostInput(mod, std::get<3>(state), mod.types[params[i].first].first, positionalArgs[i]);
                continue;
            }
            const std::string cid(
                std::get<3>(positionalArgs[i].storage()).begin(), std::get<3>(positionalArgs[i].storage()).end());
            const StringMap<HostCap>::const_iterator it { capMap.find(cid) };
            if ((static_cast<int>(std::get<0>(positionalArgs[i].storage()) != 10)
                    + static_cast<int>(it == capMap.end()))
                != 0) {
                throw std::runtime_error("invalid_data");
            }
            checkHostCap(mod, std::get<3>(state), params[i].first, it->second);
            initCap[i] = it->second;
        }
        return vmExecFrames(mod, state, fnIdx, std::move(initLoc), std::move(initCap));
    }

public:
    /// @brief Invoke one exported function with positional data and capability args.
    /// @satisfies VICTORIOS-WSBC-128
    /// @param fnName Exported function name.
    /// @param positionalArgs Positional args.
    /// @param capMap Explicit capability grants.
    /// @return Result, charged units and ordered transcript.
    VmOutcome invoke(
        const std::string& fnName, std::span<const HostValue> positionalArgs, const StringMap<HostCap>& capMap = {})
    {
        const BcModule& mod { *std::get<0>(state) };
        VmOutcome res;
        if (std::get<1>(state)) {
            std::get<2>(state)      = true;
            std::get<1>(res.result) = "reentrant_call";
            return res;
        }
        std::size_t fnIdx { 0U };
        while ((fnIdx < mod.funcs.size()) && (std::get<0>(mod.funcs[fnIdx]) != fnName)) {
            fnIdx += 1U;
        }
        if (fnIdx == mod.funcs.size()) {
            throw std::runtime_error("unknown exported function");
        }
        state = { &mod, true, false, 65536, {} };
        static const StringSet kKnown { "budget_exhausted", "reentrant_call", "argument_count", "capability_trap",
            "range_error", "invalid_data" };
        try {
            const VmValue raw { execute(fnIdx, positionalArgs, capMap) };
            res.result = { true, "",
                cloneHostOutput(mod, std::get<3>(state), mod.types[std::get<1>(mod.funcs[fnIdx])].first, raw),
                65536 - std::get<3>(state) };
        } catch (const std::range_error&) {
            res.result = { false, "range_error", HostValue {}, 65536 - std::get<3>(state) };
        } catch (const std::exception& e) {
            const std::string catOpts[2] { "invalid_data", e.what() };
            res.result = { false, catOpts[static_cast<std::size_t>(kKnown.contains(e.what()))], HostValue {},
                65536 - std::get<3>(state) };
        }
        res.transcript = std::get<4>(state);
        state          = { &mod, false, false, std::get<3>(state), {} };
        return res;
    }

private:
    /// Module pointer, active flag, reentered flag, remaining budget, and transcript.
    /// @satisfies VICTORIOS-WSBC-128
    std::tuple<const BcModule*, bool, bool, std::int64_t,
        std::vector<std::tuple<std::string, std::string, std::vector<HostValue>, std::string, HostValue>>>
        state;
};

} // namespace wsbc
