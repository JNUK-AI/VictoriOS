#pragma once

#include "Reader.hpp"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <iterator>
#include <map>
#include <set>
#include <string>
#include <tuple>
#include <utility>
#include <vector>

/// Warspite bytecode verification and execution.
namespace wsbc {

/// Track operand types, assigned data locals, and refined variant slots.
/// @satisfies VICTORIOS-WSBC-119
using FlowState = std::tuple<std::vector<std::string>, std::set<std::uint32_t>, std::map<std::uint32_t, std::uint32_t>>;

/// @brief Pop exact argument types and push one exact result type when non-empty.
/// @satisfies VICTORIOS-WSBC-119
/// @param state State.
/// @param args Positional arguments.
/// @param result Result.
/// @param err Failure diagnostic.
/// @return Pop exact argument types and push one exact result type when non-empty.
inline bool applyFlowTypes(
    FlowState& state, const std::vector<std::string>& args, const std::string& result, std::string& err)
{
    std::vector<std::string>& stack { std::get<0>(state) };
    if (stack.size() < args.size()) {
        err = "operand stack underflow";
        return false;
    }
    const std::size_t base { stack.size() - args.size() };
    for (std::size_t i { 0U }; i < args.size(); ++i) {
        if (stack[base + i] != args[i]) {
            err = "operand stack type mismatch";
            return false;
        }
    }
    stack.resize(base);
    if (!result.empty()) {
        stack.push_back(result);
    }
    return true;
}

/// @brief Verify scalar, arithmetic, relational, and equality stack effects.
/// @satisfies VICTORIOS-WSBC-119
/// @param mod Verified module.
/// @param ins Current instruction.
/// @param state State.
/// @param err Failure diagnostic.
/// @return Verify scalar, arithmetic, relational, and equality stack effects.
inline bool flowScalar(const BcModule& mod, const BcInstr& ins, FlowState& state, std::string& err)
{
    static const StringSet kNumeric { "int", "i64", "f64" };
    static const char* const kConst[5] { "int", "i64", "f64", "bool", "text" };
    static const std::uint8_t kNumericOp[22] { 0U, 0U, 0U, 0U, 0U, 0U, 0U, 0U, 0U, 1U, 0U, 1U, 1U, 1U, 1U, 1U, 1U, 1U,
        1U, 1U, 0U, 0U };
    static const std::uint8_t kEquatableOp[22] { 0U, 0U, 0U, 0U, 0U, 0U, 0U, 0U, 0U, 0U, 0U, 0U, 0U, 0U, 0U, 0U, 0U, 0U,
        0U, 0U, 1U, 1U };
    static const std::uint8_t kArity[22] { 0U, 0U, 0U, 0U, 0U, 0U, 0U, 0U, 0U, 1U, 0U, 2U, 2U, 2U, 2U, 2U, 2U, 2U, 2U,
        2U, 2U, 2U };
    static const std::uint8_t kBoolResult[22] { 0U, 0U, 0U, 0U, 0U, 0U, 0U, 0U, 0U, 0U, 0U, 0U, 0U, 0U, 0U, 0U, 1U, 1U,
        1U, 1U, 1U, 1U };
    if (ins.op == 0U) {
        if (((ins.b != 0U) + (ins.a >= mod.consts.size())) != 0)
            return rejectModule(err, "invalid PUSH_CONST operand");
        const std::uint8_t tag { std::get<0>(mod.consts[ins.a]) };
        if (tag > 4U)
            return rejectModule(err, "invalid constant tag");
        return applyFlowTypes(state, {}, kConst[tag], err);
    }
    if (ins.op == 3U) {
        if (((ins.a != 0U) + (ins.b != 0U) + std::get<0>(state).empty()) != 0)
            return rejectModule(err, "invalid POP operand or empty stack");
        std::get<0>(state).pop_back();
        return true;
    }
    if (ins.op == 4U) {
        if (((ins.a != 0U) + (ins.b != 0U)) != 0)
            return rejectModule(err, "invalid CHARGE_ONE operands");
        return true;
    }
    if (ins.op == 10U)
        return (static_cast<int>(ins.a == 0U) * static_cast<int>(ins.b == 0U)
                   * static_cast<int>(applyFlowTypes(state, { "bool" }, "bool", err)))
            != 0;
    if (((ins.op < 9U) + (ins.op > 21U)) != 0)
        return rejectModule(err, "invalid scalar opcode");
    if (((ins.a >= mod.types.size()) + (ins.b != 0U)) != 0)
        return rejectModule(err, "scalar type operand out of range");
    const std::string& type { mod.types[ins.a].first };
    const int bad { static_cast<int>(kNumericOp[ins.op]) * static_cast<int>(!kNumeric.contains(type))
        + static_cast<int>(ins.op == 15U) * static_cast<int>(type == "f64")
        + static_cast<int>(kEquatableOp[ins.op]) * static_cast<int>((mod.types[ins.a].second & 1U) == 0U) };
    if (bad != 0)
        return rejectModule(err, "scalar opcode requires a valid operand type");
    const std::string results[2] { type, "bool" };
    const std::string operands[2] { type, type };
    return applyFlowTypes(
        state, std::vector<std::string>(operands, operands + kArity[ins.op]), results[kBoolResult[ins.op]], err);
}

/// @brief Resolve composite kind, variant payload, and user declaration metadata.
/// @satisfies VICTORIOS-WSBC-119
/// @param mod Verified module.
/// @param typeName Type name.
/// @param variant Variant.
/// @param info Info.
/// @return Resolve composite kind, variant payload, and user declaration metadata.
inline bool bcCompositeInfo(const BcModule& mod, const std::string& typeName, std::uint32_t variant,
    std::tuple<std::uint8_t, std::string,
        const std::tuple<std::uint8_t, std::string, std::vector<std::pair<std::string, std::uint32_t>>>*>& info)
{
    std::uint8_t& kind { std::get<0>(info) };
    std::string& payload { std::get<1>(info) };
    info = { 0U, "", nullptr };
    if ((static_cast<int>(typeName.starts_with("[")) + static_cast<int>(typeName.ends_with("]"))) == 2) {
        kind    = 1U;
        payload = typeName.substr(1U, typeName.size() - 2U);
        return true;
    }
    if (typeName.starts_with("Map<")) {
        kind = 2U;
        return true;
    }
    if (typeName.starts_with("Option<")) {
        kind = 4U;
        if (variant > 1U)
            return false;
        const std::string values[2] { "", typeName.substr(7U, typeName.size() - 8U) };
        payload = values[variant];
        return true;
    }
    std::pair<std::string, std::string> parts;
    if (splitBinaryType(typeName, "Result<", parts.first, parts.second)) {
        kind = 4U;
        if (variant > 1U)
            return false;
        const std::string values[2] { parts.first, parts.second };
        payload = values[variant];
        return true;
    }
    for (const decltype(mod.schema.first)::value_type& d : mod.schema.first) {
        if (std::get<1>(d) == typeName) {
            std::get<2>(info) = &d;
            kind              = static_cast<std::uint8_t>(3U + std::get<0>(d));
            if (kind == 3U)
                return true;
            const std::vector<std::pair<std::string, std::uint32_t>>& variants { std::get<2>(d) };
            if (variant >= variants.size())
                return false;
            const std::uint32_t type { variants[variant].second };
            if (type != 0xFFFFFFFFU)
                payload = mod.types.at(type).first;
            return true;
        }
    }
    return false;
}

/// @brief Verify list, map, record, and variant construction and access operations.
/// @satisfies VICTORIOS-WSBC-119
/// @param mod Verified module.
/// @param ins Current instruction.
/// @param state State.
/// @param err Failure diagnostic.
/// @return Verify list, map, record, and variant construction and access operations.
inline bool flowComposite(const BcModule& mod, const BcInstr& ins, FlowState& state, std::string& err)
{
    using Decl = std::tuple<std::uint8_t, std::string, std::vector<std::pair<std::string, std::uint32_t>>>;
    using Info = std::tuple<std::uint8_t, std::string, const Decl*>;
    static const std::uint8_t kExpected[8] { 1U, 1U, 1U, 1U, 2U, 3U, 3U, 4U };
    static const std::uint8_t kZeroB[8] { 0U, 1U, 1U, 1U, 1U, 0U, 0U, 0U };
    static const std::uint8_t kArity[8] { 0U, 0U, 1U, 2U, 0U, 0U, 1U, 0U };
    static const std::uint8_t kDynamic[8] { 1U, 0U, 0U, 0U, 0U, 2U, 0U, 3U };
    static const std::uint8_t kArgSel[8][3] { { 2U, 2U, 2U }, { 0U, 0U, 0U }, { 0U, 0U, 0U }, { 0U, 1U, 0U },
        { 0U, 0U, 0U }, { 3U, 3U, 3U }, { 0U, 0U, 0U }, { 2U, 0U, 0U } };
    static const std::uint8_t kResultSel[8] { 0U, 0U, 1U, 2U, 0U, 0U, 3U, 0U };
    if (((ins.a >= mod.types.size()) + (ins.op < 22U) + (ins.op > 29U)) != 0)
        return rejectModule(err, "composite operand out of range");
    const std::size_t x { ins.op - 22U };
    const std::string& type { mod.types[ins.a].first };
    Info info { 0U, "", nullptr };
    if (!bcCompositeInfo(mod, type, ins.b, info))
        return rejectModule(err, "invalid composite type or variant");
    const std::uint8_t kind { std::get<0>(info) };
    const std::string& payload { std::get<1>(info) };
    const Decl* decl { std::get<2>(info) };
    std::size_t fieldsSize { 0U };
    if (decl != nullptr)
        fieldsSize = std::get<2>(*decl).size();
    const int bad { static_cast<int>(kind != kExpected[x]) + static_cast<int>(kZeroB[x]) * static_cast<int>(ins.b != 0U)
        + static_cast<int>(x == 0U) * static_cast<int>(ins.b > std::get<0>(state).size())
        + static_cast<int>(x == 5U)
            * (static_cast<int>(ins.b != fieldsSize) + static_cast<int>(ins.b > std::get<0>(state).size()))
        + static_cast<int>(x == 6U) * static_cast<int>(ins.b >= fieldsSize) };
    if (bad != 0)
        return rejectModule(err, "composite operand count or index mismatch");
    const std::size_t sizes[4] { kArity[x], ins.b, fieldsSize, static_cast<std::size_t>(!payload.empty()) };
    const std::size_t arity { sizes[kDynamic[x]] };
    std::vector<std::string> args;
    for (std::size_t i { 0U }; i < arity; ++i) {
        const std::size_t column { i * static_cast<std::size_t>(kDynamic[x] == 0U) };
        const std::uint8_t selector { kArgSel[x][column] };
        std::string choices[4] { type, "int", payload, "" };
        if (selector == 3U)
            choices[3] = mod.types.at(std::get<2>(*decl)[i].second).first;
        args.push_back(choices[selector]);
    }
    std::string results[4] { type, "int", payload, "" };
    if (kResultSel[x] == 3U)
        results[3] = mod.types.at(std::get<2>(*decl)[ins.b].second).first;
    return applyFlowTypes(state, args, results[kResultSel[x]], err);
}

/// @brief Verify local access, returns, tag tests, and payload refinement.
/// @satisfies VICTORIOS-WSBC-119
/// @param mod Verified module.
/// @param fnIdx Function index.
/// @param ins Current instruction.
/// @param state State.
/// @param err Failure diagnostic.
/// @return Verify local access, returns, tag tests, and payload refinement.
inline bool flowLocal(const BcModule& mod, std::size_t fnIdx, const BcInstr& ins, FlowState& state, std::string& err)
{
    using Decl = std::tuple<std::uint8_t, std::string, std::vector<std::pair<std::string, std::uint32_t>>>;
    using Info = std::tuple<std::uint8_t, std::string, const Decl*>;
    const decltype(mod.funcs)::value_type& fn { mod.funcs[fnIdx] };
    const std::vector<std::pair<std::uint32_t, std::uint8_t>>& params { std::get<3>(fn) };
    const std::vector<std::uint32_t>& locals { std::get<4>(fn) };
    if (ins.op == 8U) {
        return (static_cast<int>(ins.a == 0U) * static_cast<int>(ins.b == 0U)
                   * static_cast<int>(applyFlowTypes(state, { mod.types[std::get<1>(fn)].first }, "", err)))
            != 0;
    }
    if (((ins.a >= params.size() + locals.size()) + ((ins.a < params.size()) && (params[ins.a].second != 0U))) != 0) {
        err = "invalid or capability local slot";
        return false;
    }
    const std::string type { ins.a < params.size() ? mod.types[params[ins.a].first].first
                                                   : mod.types[locals[ins.a - params.size()]].first };
    if (ins.op == 2U) {
        const bool stored { (static_cast<int>(ins.b == 0U) * static_cast<int>(applyFlowTypes(state, { type }, "", err)))
            != 0 };
        std::get<1>(state).insert(ins.a);
        std::get<2>(state).erase(ins.a);
        return stored;
    }
    if (!std::get<1>(state).contains(ins.a)) {
        err = "unassigned local slot";
        return false;
    }
    if (ins.op == 1U) {
        return (static_cast<int>(ins.b == 0U) * static_cast<int>(applyFlowTypes(state, {}, type, err))) != 0;
    }
    Info info { 0U, "", nullptr };
    if (!bcCompositeInfo(mod, type, ins.b, info)) {
        err = "tag operation has an invalid variant";
        return false;
    }
    if (ins.op == 30U) {
        return applyFlowTypes(state, {}, "bool", err);
    }
    const std::map<std::uint32_t, std::uint32_t>::const_iterator refined { std::get<2>(state).find(ins.a) };
    const std::uint32_t refinedVariant { refined == std::get<2>(state).end() ? 0xFFFFFFFFU : refined->second };
    if (((ins.op != 31U) + std::get<1>(info).empty() + (refinedVariant != ins.b)) != 0) {
        err = "UNWRAP_PAYLOAD requires an exact payload refinement";
        return false;
    }
    return applyFlowTypes(state, {}, std::get<1>(info), err);
}

/// @brief Produce successors for jumps and refined conditional branches.
/// @satisfies VICTORIOS-WSBC-119
/// @param mod Verified module.
/// @param fnIdx Function index.
/// @param pc Instruction index.
/// @param state State.
/// @param result Result.
inline void flowControl(const BcModule& mod, std::size_t fnIdx, std::size_t pc, const FlowState& state,
    std::tuple<std::vector<std::pair<std::size_t, FlowState>>, std::string>& result)
{
    const std::vector<BcInstr>& instrs { std::get<6>(mod.funcs[fnIdx]) };
    const BcInstr& ins { instrs[pc] };
    std::vector<std::pair<std::size_t, FlowState>>& successors { std::get<0>(result) };
    std::string& err { std::get<1>(result) };
    FlowState next { state };
    if (((ins.op < 5U) + (ins.op > 7U)) != 0) {
        err = "invalid control opcode";
        return;
    }
    if (ins.op == 5U) {
        if (((ins.b != 0U) + (ins.a >= instrs.size())) != 0) {
            err = "invalid jump operand";
            return;
        }
        successors.emplace_back(ins.a, std::move(next));
        return;
    }
    if (((ins.b != 0U) + (ins.a >= instrs.size()) + ((pc + 1U) >= instrs.size())) != 0) {
        err = "invalid conditional jump operand";
        return;
    }
    if (!applyFlowTypes(next, { "bool" }, "", err)) {
        return;
    }
    successors.emplace_back(ins.a, next);
    successors.emplace_back(pc + 1U, next);
}

/// @brief Classify a checked instruction.
/// @satisfies VICTORIOS-WSBC-119
/// @param opcode Verified operation code.
/// @return Instruction category.
inline std::uint8_t instructionKind(std::uint8_t opcode)
{
    static const std::uint8_t kKind[35] { 1U, 2U, 2U, 1U, 1U, 3U, 3U, 3U, 2U, 1U, 1U, 1U, 1U, 1U, 1U, 1U, 1U, 1U, 1U,
        1U, 1U, 1U, 4U, 4U, 4U, 4U, 4U, 4U, 4U, 4U, 2U, 2U, 5U, 5U, 5U };
    return kKind[opcode];
}

/// @brief Advance one typed flow state and produce its control-flow successors.
/// @satisfies VICTORIOS-WSBC-119
/// @param mod Verified module.
/// @param fnIdx Function index.
/// @param pc Instruction index.
/// @param state State.
/// @param result Result.
inline void stepFlowInstruction(const BcModule& mod, std::size_t fnIdx, std::size_t pc, const FlowState& state,
    std::tuple<std::vector<std::pair<std::size_t, FlowState>>, std::string>& result)
{
    const std::vector<BcInstr>& instrs { std::get<6>(mod.funcs[fnIdx]) };
    const BcInstr& ins { instrs[pc] };
    std::vector<std::pair<std::size_t, FlowState>>& successors { std::get<0>(result) };
    std::string& err { std::get<1>(result) };
    if (ins.op > 34U) {
        err = "unknown instruction opcode";
        return;
    }
    FlowState next { state };
    bool ok { false };
    Signature sig;
    switch (instructionKind(ins.op)) {
    case 1U:
        ok = flowScalar(mod, ins, next, err);
        break;
    case 2U:
        ok = flowLocal(mod, fnIdx, ins, next, err);
        break;
    case 3U:
        flowControl(mod, fnIdx, pc, state, result);
        return;
    case 4U:
        ok = flowComposite(mod, ins, next, err);
        break;
    case 5U:
        ok = (static_cast<int>(verifyCallTarget(mod, fnIdx, ins, sig, err))
                 * static_cast<int>(applyFlowTypes(next, sig.params, sig.result, err)))
            != 0;
        break;
    default:
        err = "unknown instruction opcode";
        return;
    }
    if (!ok) {
        if (err.empty()) {
            err = "instruction verification failed";
        }
        return;
    }
    if (ins.op == 8U)
        return;
    if ((pc + 1U) >= instrs.size()) {
        err = "missing RET at end of function";
        return;
    }
    successors.emplace_back(pc + 1U, std::move(next));
}

/// @brief Keep only facts common to both paths.
/// @satisfies VICTORIOS-WSBC-138
/// @param prior Accumulated state.
/// @param incoming Incoming edge state.
/// @return Merged state.
inline FlowState intersectStates(const FlowState& prior, const FlowState& incoming)
{
    FlowState merged { prior };
    std::get<1>(merged).clear();
    std::set_intersection(std::get<1>(prior).begin(), std::get<1>(prior).end(), std::get<1>(incoming).begin(),
        std::get<1>(incoming).end(), std::inserter(std::get<1>(merged), std::get<1>(merged).end()));
    std::get<2>(merged).clear();
    std::set_intersection(std::get<2>(prior).begin(), std::get<2>(prior).end(), std::get<2>(incoming).begin(),
        std::get<2>(incoming).end(), std::inserter(std::get<2>(merged), std::get<2>(merged).end()),
        std::less<std::pair<const std::uint32_t, std::uint32_t>> {});
    return merged;
}

/// @brief Compute the set of instruction indices targeted by explicit jump opcodes.
/// @satisfies VICTORIOS-WSBC-138
/// @param instrs Instruction list for one function.
/// @return Boolean vector indexed by program counter.
inline std::vector<bool> computeJumpTargets(const std::vector<BcInstr>& instrs)
{
    std::vector<bool> targets(instrs.size(), false);
    for (const BcInstr& ins : instrs) {
        if ((ins.op >= 5U) && (ins.op <= 7U) && (ins.a < instrs.size())) {
            targets[ins.a] = true;
        }
    }
    return targets;
}

/// @brief Push one uncharged successor edge during cycle detection.
/// @satisfies VICTORIOS-WSBC-138
/// @param target Successor program counter.
/// @param color Node visitation states (`0`=new, `1`=active, `2`=done).
/// @param dfs Explicit iterative traversal stack.
/// @return True when `target` closes an uncharged control-flow cycle.
inline bool visitUnchargedEdge(
    std::size_t target, const std::vector<std::uint8_t>& color, std::vector<std::pair<std::size_t, bool>>& dfs)
{
    if (color[target] == 1U) {
        return true;
    }
    if (color[target] == 0U) {
        dfs.emplace_back(target, false);
    }
    return false;
}

/// @brief Push all uncharged outgoing edges from instruction `pc` during cycle detection.
/// @satisfies VICTORIOS-WSBC-138
/// @param instrs Verified instruction list.
/// @param pc Current program counter.
/// @param color Node visitation states (`0`=new, `1`=active, `2`=done).
/// @param dfs Explicit iterative traversal stack.
/// @return True when any outgoing edge closes an uncharged cycle.
inline bool pushUnchargedEdges(const std::vector<BcInstr>& instrs, std::size_t pc,
    const std::vector<std::uint8_t>& color, std::vector<std::pair<std::size_t, bool>>& dfs)
{
    const BcInstr& ins { instrs[pc] };
    if ((ins.op == 4U) || (ins.op == 8U)) {
        return false;
    }
    if (ins.op == 5U) {
        return visitUnchargedEdge(ins.a, color, dfs);
    }
    if ((ins.op == 6U) || (ins.op == 7U)) {
        return visitUnchargedEdge(ins.a, color, dfs) || visitUnchargedEdge(pc + 1U, color, dfs);
    }
    return ((pc + 1U) < instrs.size()) && visitUnchargedEdge(pc + 1U, color, dfs);
}

/// @brief Reject any control-flow cycle that avoids `CHARGE_ONE` (`op == 4U`).
/// @satisfies VICTORIOS-WSBC-138
/// @param instrs Verified instruction list.
/// @return True when a cycle exists without executing `CHARGE_ONE`.
inline bool hasUnchargedCycle(const std::vector<BcInstr>& instrs)
{
    std::vector<std::uint8_t> color(instrs.size(), 0U);
    std::vector<std::pair<std::size_t, bool>> dfs { { 0U, false } };
    while (!dfs.empty()) {
        const std::pair<std::size_t, bool> frame { dfs.back() };
        dfs.pop_back();
        const std::size_t pc { frame.first };
        if (frame.second) {
            color[pc] = 2U;
            continue;
        }
        if (color[pc] != 0U) {
            continue;
        }
        color[pc] = 1U;
        dfs.emplace_back(pc, true);
        if (pushUnchargedEdges(instrs, pc, color, dfs)) {
            return true;
        }
    }
    return false;
}

/// @brief Track merged flow states, reachability flags, and pending worklist indices.
/// @satisfies VICTORIOS-WSBC-138
struct FlowWorkState {
    /// @brief Per-instruction merged flow states indexed by program counter.
    std::vector<FlowState> states;
    /// @brief Per-instruction reachability flags indexed by program counter.
    std::vector<bool> reach;
    /// @brief Pending program counter indices awaiting abstract stepping.
    std::vector<std::size_t> work;
};

/// @brief Apply `IS_TAG` refinement to the matching branch edge when not entered via jump.
/// @satisfies VICTORIOS-WSBC-138
/// @param instrs Verified instruction list.
/// @param isJumpTarget Flags indicating PCs targeted by jumps.
/// @param pc Current branch program counter.
/// @param edges Outgoing branch edges updated in place.
inline void applyBranchTagRefinement(const std::vector<BcInstr>& instrs, const std::vector<bool>& isJumpTarget,
    std::size_t pc, std::vector<std::pair<std::size_t, FlowState>>& edges)
{
    const BcInstr& curIns { instrs[pc] };
    const bool canRefine { ((curIns.op == 6U) || (curIns.op == 7U)) && (pc > 0U) && !isJumpTarget[pc]
        && (instrs[pc - 1U].op == 30U) && (edges.size() == 2U) };
    if (canRefine) {
        const std::size_t edge { static_cast<std::size_t>(curIns.op == 6U) };
        std::get<2>(edges[edge].second)[instrs[pc - 1U].a] = instrs[pc - 1U].b;
    }
}

/// @brief Merge outgoing abstract edges into the worklist state, validating targets and stack depth.
/// @satisfies VICTORIOS-WSBC-138
/// @param instrCount Total instructions in function.
/// @param maxStack Declared maximum stack height.
/// @param edges Outgoing `(target, state)` edges.
/// @param flow Mutable worklist state.
/// @param err Failure diagnostic populated on rejection.
/// @return True when all edges merged cleanly.
inline bool mergeFlowEdges(std::size_t instrCount, std::uint32_t maxStack,
    const std::vector<std::pair<std::size_t, FlowState>>& edges, FlowWorkState& flow, std::string& err)
{
    for (const std::pair<std::size_t, FlowState>& edge : edges) {
        const std::size_t target { edge.first };
        if ((target >= instrCount) || (std::get<0>(edge.second).size() > maxStack))
            return rejectModule(err, "invalid target or maxStack exceeded");
        if (!flow.reach[target]) {
            flow.states[target] = edge.second;
            flow.reach[target]  = true;
            flow.work.push_back(target);
            continue;
        }
        if (std::get<0>(flow.states[target]) != std::get<0>(edge.second))
            return rejectModule(err, "incompatible stack types at merge");
        FlowState merged { intersectStates(flow.states[target], edge.second) };
        const bool changed { merged != flow.states[target] };
        flow.states[target] = std::move(merged);
        if (changed)
            flow.work.push_back(target);
    }
    return true;
}

/// @brief Interpret every reachable instruction and reject invalid or dead flow.
/// @satisfies VICTORIOS-WSBC-138
/// @param mod Verified module.
/// @param fnIdx Function index.
/// @param err Failure diagnostic.
/// @return Interpret every reachable instruction and reject invalid or dead flow.
inline bool verifyReachAndRefinement(const BcModule& mod, std::size_t fnIdx, std::string& err)
{
    const decltype(mod.funcs)::value_type& fn { mod.funcs[fnIdx] };
    const std::vector<BcInstr>& instrs { std::get<6>(fn) };
    if (instrs.empty() || (instrs[0U].op != 4U))
        return rejectModule(err, "missing entry CHARGE_ONE");
    const std::vector<bool> isJumpTarget { computeJumpTargets(instrs) };
    FlowWorkState flow { std::vector<FlowState>(instrs.size()), std::vector<bool>(instrs.size(), false), { 0U } };
    for (std::size_t i { 0U }; i < std::get<3>(fn).size(); ++i) {
        if (std::get<3>(fn)[i].second == 0U)
            std::get<1>(flow.states[0]).insert(static_cast<std::uint32_t>(i));
    }
    flow.reach[0U] = true;
    while (!flow.work.empty()) {
        const std::size_t pc { flow.work.back() };
        flow.work.pop_back();
        std::tuple<std::vector<std::pair<std::size_t, FlowState>>, std::string> stepped;
        stepFlowInstruction(mod, fnIdx, pc, flow.states[pc], stepped);
        if (!std::get<1>(stepped).empty())
            return rejectModule(err, std::get<1>(stepped));
        applyBranchTagRefinement(instrs, isJumpTarget, pc, std::get<0>(stepped));
        if (!mergeFlowEdges(instrs.size(), std::get<2>(fn), std::get<0>(stepped), flow, err))
            return false;
    }
    if (std::find(flow.reach.begin(), flow.reach.end(), false) != flow.reach.end())
        return rejectModule(err, "unreachable instruction detected");
    return hasUnchargedCycle(instrs) ? rejectModule(err, "uncharged control-flow cycle") : true;
}

/// @brief Verify declarations, function headers, calls, and typed control flow.
/// @satisfies VICTORIOS-WSBC-138
/// @param mod Verified module.
/// @param err Failure diagnostic.
/// @return Verify declarations, function headers, calls, and typed control flow.
inline bool verifyBytecodeModule(const BcModule& mod, std::string& err)
{
    if (mod.funcs.empty() || !verifyDeclsAndTypes(mod, err)) {
        err = err.empty() ? "empty function table" : err;
        return false;
    }
    StringSet fnNames;
    for (std::size_t i { 0U }; i < mod.funcs.size(); ++i) {
        if (!verifyFuncHeader(mod, i, fnNames, err) || !verifyReachAndRefinement(mod, i, err)) {
            return false;
        }
    }
    return true;
}

} // namespace wsbc
