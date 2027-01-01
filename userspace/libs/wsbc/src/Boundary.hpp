#pragma once
#include <wsbc/Runtime.hpp>

#include "Flow.hpp"
#include "Operations.hpp"

#include <cmath>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <map>
#include <set>
#include <span>
#include <stdexcept>
#include <string>
#include <tuple>
#include <utility>
#include <vector>

/// Warspite bytecode verification and execution.
namespace wsbc {

/// @brief Split a binary generic inner string into its two type arguments.
/// @satisfies VICTORIOS-WSBC-127
/// @param inner Inner.
/// @return Split a binary generic inner string into its two type arguments.
inline std::pair<std::string, std::string> vmSplitPair(const std::string& inner)
{
    std::size_t depth { 0U };
    for (std::size_t i { 0U }; i < inner.size(); ++i) {
        if ((inner[i] == '<') || (inner[i] == '[')) {
            depth += 1U;
        } else if ((inner[i] == '>') || (inner[i] == ']')) {
            depth -= 1U;
        } else if ((inner[i] == ',') && (depth == 0U)) {
            std::size_t right { i + 1U };
            while ((right < inner.size()) && (inner[right] == ' ')) {
                right += 1U;
            }
            return { inner.substr(0U, i), inner.substr(right) };
        } else {
            // Other characters preserve angle nesting depth.
        }
    }
    return { inner, "" };
}

/// @brief Look up one declared record or union definition by name.
/// @satisfies VICTORIOS-WSBC-127
/// @param mod Verified module.
/// @param name Name.
/// @return Look up one declared record or union definition by name.
inline const std::tuple<std::uint8_t, std::string, std::vector<std::pair<std::string, std::uint32_t>>>* vmFindTypeDecl(
    const BcModule& mod, const std::string& name)
{
    for (const std::tuple<std::uint8_t, std::string, std::vector<std::pair<std::string, std::uint32_t>>>& d :
        mod.schema.first) {
        if (std::get<1>(d) == name) {
            return &d;
        }
    }
    return nullptr;
}

/// @brief Validate one host capability handle against its declaration in order.
/// @satisfies VICTORIOS-WSBC-126
/// @param mod Verified module.
/// @param budgetLeft Budget left.
/// @param capIdx Cap idx.
/// @param cap Cap.
inline void checkHostCap(const BcModule& mod, std::int64_t& budgetLeft, std::uint32_t capIdx, const HostCap& cap)
{
    const std::vector<std::tuple<std::string, std::vector<std::uint32_t>, std::uint32_t>>& opDecls {
        mod.schema.second[capIdx].second
    };
    const std::vector<std::tuple<std::string, bool, bool>>& slots { std::get<2>(cap.meta) };
    if (!std::get<1>(cap.meta) || (slots.size() != opDecls.size())) {
        throw std::runtime_error("invalid_data");
    }
    for (const std::tuple<std::string, std::vector<std::uint32_t>, std::uint32_t>& opDecl : opDecls) {
        vmCharge(budgetLeft);
        bool ok { false };
        for (const std::tuple<std::string, bool, bool>& slot : slots) {
            if (std::get<0>(slot) == std::get<0>(opDecl)) {
                ok = std::get<1>(slot) && std::get<2>(slot);
                break;
            }
        }
        if (!ok) {
            throw std::runtime_error("invalid_data");
        }
    }
}

/// @brief Validate `i64`, `bool`, or `text` scalar host values without charging units.
/// @satisfies VICTORIOS-WSBC-126
/// @param tn Canonical type name.
/// @param val Host scalar value.
/// @return Validated scalar value.
inline VmValue checkHostOtherScalar(const std::string& tn, const HostValue& val)
{
    const int want { (tn == "i64") ? 1 : ((tn == "bool") ? 3 : 4) };
    if (std::get<0>(val.storage()) != want) {
        throw std::runtime_error("invalid_data");
    }
    if ((want == 3) && (std::get<1>(val.storage()) != 0) && (std::get<1>(val.storage()) != 1)) {
        throw std::runtime_error("invalid_data");
    }
    if ((want == 4) && (std::get<3>(val.storage()).size() > 2147483647U)) {
        throw std::range_error("range_error");
    }
    return val;
}

/// @brief Validate one scalar host value without charging units.
/// @satisfies VICTORIOS-WSBC-126
/// @param tn Canonical type name.
/// @param val Val.
/// @return Validate one scalar host value without charging units.
inline VmValue checkHostScalar(const std::string& tn, const HostValue& val)
{
    if (tn == "int") {
        if (std::get<0>(val.storage()) != 0) {
            throw std::runtime_error("invalid_data");
        }
        if ((std::get<1>(val.storage()) < -2147483648LL) || (std::get<1>(val.storage()) > 2147483647LL)) {
            throw std::range_error("range_error");
        }
        return val;
    }
    if (tn == "f64") {
        if (std::get<0>(val.storage()) != 2) {
            throw std::runtime_error("invalid_data");
        }
        return VmValue { VmStorage { 2, 0, vmCanonF64(std::get<2>(val.storage())), {}, {}, {} } };
    }
    return checkHostOtherScalar(tn, val);
}

/// @brief Resolve one union, Option, or Result tag to its payload type and code.
/// @satisfies VICTORIOS-WSBC-126
/// @param mod Verified module.
/// @param tn Canonical type name.
/// @param val Val.
/// @return Resolve one union, option, or result tag to its payload type and code.
inline std::tuple<std::uint64_t, bool, std::string> vmResolveUnionTag(
    const BcModule& mod, const std::string& tn, const HostValue& val)
{
    const std::string vt(std::get<3>(val.storage()).begin(), std::get<3>(val.storage()).end());
    if (tn.starts_with("Option<")) {
        const std::uint64_t isSome { static_cast<std::uint64_t>(vt == "Some") };
        if ((vt != "Some") && (vt != "None")) {
            throw std::runtime_error("invalid_data");
        }
        return { (isSome << 32U) | isSome, isSome != 0ULL, tn.substr(7U, tn.size() - 8U) };
    }
    if (tn.starts_with("Result<")) {
        const std::pair<std::string, std::string> pr { vmSplitPair(tn.substr(7U, tn.size() - 8U)) };
        if ((vt != "Ok") && (vt != "Err")) {
            throw std::runtime_error("invalid_data");
        }
        return { (1ULL << 32U) | static_cast<std::uint64_t>(vt != "Ok"), true, (vt == "Ok") ? pr.first : pr.second };
    }
    const std::tuple<std::uint8_t, std::string, std::vector<std::pair<std::string, std::uint32_t>>>* d { vmFindTypeDecl(
        mod, tn) };
    const std::vector<std::pair<std::string, std::uint32_t>>& vs {
        (d != nullptr) ? std::get<2>(*d) : throw std::runtime_error("invalid_data")
    };
    for (std::size_t i { 0U }; i < vs.size(); ++i) {
        if (vs[i].first == vt) {
            const bool hp { vs[i].second != 0xFFFFFFFFU };
            return { (static_cast<std::uint64_t>(hp) << 32U) | static_cast<std::uint64_t>(i), hp,
                hp ? mod.types[vs[i].second].first : "" };
        }
    }
    throw std::runtime_error("invalid_data");
}

/// @brief Validate and queue list elements or map pairs.
/// @satisfies VICTORIOS-WSBC-126
/// @param task Current input node.
/// @param work Pending children.
/// @param done Validated nodes.
inline void queueSequence(const std::tuple<std::string, const HostValue*, std::size_t>& task,
    std::vector<std::tuple<std::string, const HostValue*, bool>>& work,
    std::vector<std::tuple<std::uint8_t, std::uint64_t, std::u16string, std::pair<std::size_t, std::size_t>>>& done)
{
    const std::string& tn { std::get<0>(task) };
    const HostValue& val { *std::get<1>(task) };
    const std::size_t base { std::get<2>(task) };
    const bool isList { tn.starts_with("[") };
    static const int kSeqTag[2] { 6, 9 };
    static const std::size_t kStride[2] { 1U, 2U };
    const std::size_t m { static_cast<std::size_t>(!isList) };
    if ((static_cast<int>(std::get<0>(val.storage()) != kSeqTag[m])
            + (static_cast<int>(m) * static_cast<int>(std::get<1>(val.storage()) != 0))
            + (static_cast<int>(m) * static_cast<int>((std::get<5>(val.storage()).size() % 2U) != 0U)))
        != 0) {
        throw std::runtime_error("invalid_data");
    }
    done.emplace_back(static_cast<std::uint8_t>(kSeqTag[m]), 0ULL, u"",
        std::pair<std::size_t, std::size_t> { base, std::get<5>(val.storage()).size() });
    const std::pair<std::string, std::string> pr { vmSplitPair(tn.substr(1U + (3U * m), tn.size() - (2U + (3U * m)))) };
    for (std::size_t i { std::get<5>(val.storage()).size() / kStride[m] }; i > 0U; --i) {
        if (!isList) {
            work.emplace_back(pr.second, &std::get<5>(val.storage())[((i - 1U) * 2U) + 1U], false);
        }
        work.emplace_back(pr.first, &std::get<5>(val.storage())[(i - 1U) * kStride[m]], true);
    }
}

/// @brief Process one non-leaf node during iterative host input validation.
/// @satisfies VICTORIOS-WSBC-126
/// @param mod Verified module.
/// @param budgetLeft Budget left.
/// @param task Task.
/// @param work Work.
/// @param done Done.
inline void vmStepCheckNode(const BcModule& mod, std::int64_t& budgetLeft,
    const std::tuple<std::string, const HostValue*, std::size_t>& task,
    std::vector<std::tuple<std::string, const HostValue*, bool>>& work,
    std::vector<std::tuple<std::uint8_t, std::uint64_t, std::u16string, std::pair<std::size_t, std::size_t>>>& done)
{
    const std::string& tn { std::get<0>(task) };
    const HostValue& val { *std::get<1>(task) };
    const std::size_t base { std::get<2>(task) };
    const bool isList { tn.starts_with("[") };
    if ((static_cast<int>(isList) + (2 * static_cast<int>(tn.starts_with("Map<")))) != 0) {
        queueSequence(task, work, done);
        return;
    }
    const std::tuple<std::uint8_t, std::string, std::vector<std::pair<std::string, std::uint32_t>>>* const d {
        vmFindTypeDecl(mod, tn)
    };
    if ((d != nullptr) && (std::get<0>(*d) == 0U)) {
        if ((static_cast<int>(std::get<0>(val.storage()) != 7)
                + static_cast<int>(std::get<5>(val.storage()).size() != std::get<2>(*d).size()))
            != 0) {
            throw std::runtime_error("invalid_data");
        }
        done.emplace_back(7U, 0ULL, u"", std::pair<std::size_t, std::size_t> { base, std::get<2>(*d).size() });
        for (std::size_t i { std::get<2>(*d).size() }; i > 0U; --i) {
            work.emplace_back(
                mod.types[std::get<2>(*d)[i - 1U].second].first, &std::get<5>(val.storage())[i - 1U], true);
        }
        return;
    }
    if (std::get<0>(val.storage()) != 8) {
        throw std::runtime_error("invalid_data");
    }
    vmCharge(budgetLeft);
    const std::tuple<std::uint64_t, bool, std::string> uInfo { vmResolveUnionTag(mod, tn, val) };
    if (std::get<5>(val.storage()).size() != static_cast<std::size_t>(std::get<1>(uInfo))) {
        throw std::runtime_error("invalid_data");
    }
    done.emplace_back(8U, std::get<0>(uInfo), std::get<3>(val.storage()),
        std::pair<std::size_t, std::size_t> { base, static_cast<std::size_t>(std::get<1>(uInfo)) });
    if (std::get<1>(uInfo)) {
        work.emplace_back(std::get<2>(uInfo), &std::get<5>(val.storage())[0U], false);
    }
}

/// @brief Reduce completed container nodes on top of the pending stack.
/// @satisfies VICTORIOS-WSBC-126
/// @param values Completed child value stack.
/// @param pending Pending container node stack.
inline void reduceCompletedNodes(std::vector<VmValue>& values,
    std::vector<std::tuple<std::uint8_t, std::uint64_t, std::u16string, std::pair<std::size_t, std::size_t>>>& pending)
{
    while (!pending.empty()) {
        const auto pd { pending.back() };
        const std::size_t base { std::get<3>(pd).first };
        const std::size_t count { std::get<3>(pd).second };
        if ((values.size() - base) < count) {
            break;
        }
        pending.pop_back();
        VmStorage storage { static_cast<int>(std::get<0>(pd)), static_cast<std::int64_t>(std::get<1>(pd)), 0.0,
            std::get<2>(pd), {}, {} };
        std::get<5>(storage).assign(values.begin() + static_cast<std::ptrdiff_t>(base),
            values.begin() + static_cast<std::ptrdiff_t>(base + count));
        values.resize(base);
        if (std::get<0>(pd) == 9U) {
            vmSortMap(std::get<5>(storage));
        }
        values.push_back(VmValue { std::move(storage) });
    }
}

/// @brief Validate one incoming host value iteratively with exact micro-ordering.
/// @satisfies VICTORIOS-WSBC-126
/// @param mod Verified module.
/// @param budgetLeft Budget left.
/// @param typeName Type name.
/// @param root Root.
/// @return Validate one incoming host value iteratively with exact micro-ordering.
inline VmValue checkHostInput(
    const BcModule& mod, std::int64_t& budgetLeft, const std::string& typeName, const HostValue& root)
{
    static const StringSet kScalars { "int", "i64", "f64", "bool", "text" };
    std::vector<std::tuple<std::string, const HostValue*, bool>> work { { typeName, &root, false } };
    std::vector<std::tuple<std::uint8_t, std::uint64_t, std::u16string, std::pair<std::size_t, std::size_t>>> pending;
    std::vector<VmValue> values;
    while (!work.empty()) {
        const std::tuple<std::string, const HostValue*, bool> cur { work.back() };
        work.pop_back();
        if (std::get<2>(cur)) {
            vmCharge(budgetLeft);
        }
        const std::string& tn { std::get<0>(cur) };
        const HostValue& v { *std::get<1>(cur) };
        if (tn == "bytes") {
            if (std::get<0>(v.storage()) != 5) {
                throw std::runtime_error("invalid_data");
            }
            vmChargeN(budgetLeft, static_cast<std::uint64_t>(std::get<4>(v.storage()).size()));
            if (std::get<1>(v.storage()) != 0) {
                throw std::runtime_error("invalid_data");
            }
            values.push_back(makeVmBytes(std::get<4>(v.storage())));
        } else if (kScalars.contains(tn)) {
            values.push_back(checkHostScalar(tn, v));
        } else {
            vmStepCheckNode(mod, budgetLeft, { tn, &v, values.size() }, work, pending);
        }
        reduceCompletedNodes(values, pending);
    }
    if ((values.size() != 1U) || !pending.empty()) {
        throw std::runtime_error("invalid_data");
    }
    return values.back();
}

/// @brief Return true when a declared type contains bytes or Map at any depth.
/// @satisfies VICTORIOS-WSBC-127
/// @param mod Verified module.
/// @param typeName Type name.
/// @return True when a declared type contains bytes or map at any depth.
inline bool needsVmClone(const BcModule& mod, const std::string& typeName)
{
    std::vector<std::string> stack { typeName };
    while (!stack.empty()) {
        const std::string cur { stack.back() };
        stack.pop_back();
        if ((cur == "bytes") || cur.starts_with("Map<")) {
            return true;
        }
        if (cur.starts_with("[")) {
            stack.push_back(cur.substr(1U, cur.size() - 2U));
        } else if (cur.starts_with("Option<")) {
            stack.push_back(cur.substr(7U, cur.size() - 8U));
        } else if (cur.starts_with("Result<")) {
            const std::pair<std::string, std::string> pr { vmSplitPair(cur.substr(7U, cur.size() - 8U)) };
            stack.push_back(pr.first);
            stack.push_back(pr.second);
        } else {
            const std::tuple<std::uint8_t, std::string, std::vector<std::pair<std::string, std::uint32_t>>>* d {
                vmFindTypeDecl(mod, cur)
            };
            if (d != nullptr) {
                for (const std::pair<std::string, std::uint32_t>& f : std::get<2>(*d)) {
                    if (f.second != 0xFFFFFFFFU) {
                        stack.push_back(mod.types[f.second].first);
                    }
                }
            }
        }
    }
    return false;
}

/// @brief Resolve the payload type name of a sum variant during output cloning.
/// @satisfies VICTORIOS-WSBC-127
/// @param mod Verified module.
/// @param tn Canonical type name.
/// @param rawBits Raw bits.
/// @return Resolve the payload type name of a sum variant during output cloning.
inline std::string vmCloneVariantType(const BcModule& mod, const std::string& tn, std::uint64_t rawBits)
{
    if (tn.starts_with("Option<")) {
        return tn.substr(7U, tn.size() - 8U);
    }
    if (tn.starts_with("Result<")) {
        const std::pair<std::string, std::string> pr { vmSplitPair(tn.substr(7U, tn.size() - 8U)) };
        return ((rawBits & 0xFFFFFFFFULL) == 0ULL) ? pr.first : pr.second;
    }
    const std::tuple<std::uint8_t, std::string, std::vector<std::pair<std::string, std::uint32_t>>>* d { vmFindTypeDecl(
        mod, tn) };
    const std::size_t vi { static_cast<std::size_t>(rawBits & 0xFFFFFFFFULL) };
    return mod.types[std::get<2>(*d)[vi].second].first;
}

/// @brief Push one composite value's children onto the iterative output-clone worklist.
/// @satisfies VICTORIOS-WSBC-127
/// @param mod Verified module.
/// @param budgetLeft Budget left.
/// @param node Node.
/// @param work Work.
/// @param out Destination.
inline void vmPushCloneWork(const BcModule& mod, std::int64_t& budgetLeft,
    const std::pair<std::string, const VmValue*>& node, std::vector<std::tuple<std::string, const VmValue*, int>>& work,
    std::vector<VmValue>& out)
{
    const std::string& tn { node.first };
    const VmValue& v { *node.second };
    if (tn.starts_with("Map<")) {
        work.emplace_back(tn, &v, 1);
        const std::pair<std::string, std::string> pr { vmSplitPair(tn.substr(4U, tn.size() - 5U)) };
        for (std::size_t i { std::get<5>(v.storage()).size() / 2U }; i > 0U; --i) {
            work.emplace_back(pr.second, &std::get<5>(v.storage())[((i - 1U) * 2U) + 1U], 0);
            work.emplace_back(pr.first, &std::get<5>(v.storage())[(i - 1U) * 2U], 2);
        }
        return;
    }
    if (tn.starts_with("[")) {
        work.emplace_back(tn, &v, 1);
        const std::string elem { tn.substr(1U, tn.size() - 2U) };
        for (std::size_t i { std::get<5>(v.storage()).size() }; i > 0U; --i) {
            work.emplace_back(elem, &std::get<5>(v.storage())[i - 1U], 2);
        }
        return;
    }
    const std::tuple<std::uint8_t, std::string, std::vector<std::pair<std::string, std::uint32_t>>>* d { vmFindTypeDecl(
        mod, tn) };
    if ((d != nullptr) && (std::get<0>(*d) == 0U)) {
        work.emplace_back(tn, &v, 1);
        const std::vector<std::pair<std::string, std::uint32_t>>& fs { std::get<2>(*d) };
        for (std::size_t i { fs.size() }; i > 0U; --i) {
            work.emplace_back(mod.types[fs[i - 1U].second].first, &std::get<5>(v.storage())[i - 1U], 2);
        }
        return;
    }
    vmCharge(budgetLeft);
    const std::uint64_t rawBits { static_cast<std::uint64_t>(std::get<1>(v.storage())) };
    if ((rawBits >> 32U) == 0ULL) {
        out.push_back(v);
        return;
    }
    work.emplace_back(tn, &v, 1);
    work.emplace_back(vmCloneVariantType(mod, tn, rawBits), &std::get<5>(v.storage())[0U], 0);
}

/// @brief Clone mutable bytes, map, and wrapper nodes iteratively with exact charges.
/// @satisfies VICTORIOS-WSBC-127
/// @param mod Verified module.
/// @param budgetLeft Budget left.
/// @param typeName Type name.
/// @param root Root.
/// @return Clone mutable bytes, map, and wrapper nodes iteratively with exact charges.
inline HostValue cloneHostOutput(
    const BcModule& mod, std::int64_t& budgetLeft, const std::string& typeName, const VmValue& root)
{
    if (!needsVmClone(mod, typeName)) {
        return root;
    }
    std::vector<std::tuple<std::string, const VmValue*, int>> work { { typeName, &root, 0 } };
    std::vector<VmValue> out;
    while (!work.empty()) {
        const std::tuple<std::string, const VmValue*, int> item { work.back() };
        work.pop_back();
        const std::string& tn { std::get<0>(item) };
        const VmValue& v { *std::get<1>(item) };
        if (std::get<2>(item) == 1) {
            const std::size_t base { out.size() - std::get<5>(v.storage()).size() };
            VmStorage storage { std::get<0>(v.storage()), std::get<1>(v.storage()), std::get<2>(v.storage()),
                std::get<3>(v.storage()), std::get<4>(v.storage()), {} };
            std::get<5>(storage).assign(out.begin() + static_cast<std::ptrdiff_t>(base), out.end());
            out.resize(base);
            out.push_back(HostValue { std::move(storage) });
            continue;
        }
        if (std::get<2>(item) == 2) {
            vmCharge(budgetLeft);
        }
        if (!needsVmClone(mod, tn)) {
            out.push_back(v);
        } else if (tn == "bytes") {
            vmChargeN(budgetLeft, static_cast<std::uint64_t>(std::get<4>(v.storage()).size()));
            out.push_back(makeVmBytes(std::get<4>(v.storage())));
        } else {
            vmPushCloneWork(mod, budgetLeft, { tn, &v }, work, out);
        }
    }
    return out.back();
}

}
