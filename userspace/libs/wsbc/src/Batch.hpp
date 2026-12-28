#pragma once

#include "Execute.hpp"
#include "Json.hpp"
#include "Output.hpp"
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <deque>
#include <map>
#include <memory>
#include <set>
#include <stdexcept>
#include <string>
#include <tuple>
#include <utility>
#include <vector>

/// Warspite bytecode verification and execution.
namespace wsbc {

/// @brief Decode one even-length hexadecimal string into raw bytes.
/// @satisfies VICTORIOS-WSBC-131
/// @param hex Hex.
/// @param out Destination.
/// @return Decode one even-length hexadecimal string into raw bytes.
inline bool decodeHex(const std::string& hex, std::vector<std::uint8_t>& out)
{
    if ((hex.size() % 2U) != 0U) {
        return false;
    }
    out.clear();
    for (std::size_t i { 0U }; i < hex.size(); i += 2U) {
        std::uint32_t hi { 0U };
        std::uint32_t lo { 0U };
        if (!jsonHexNib(hex[i], hi) || !jsonHexNib(hex[i + 1U], lo)) {
            return false;
        }
        out.push_back(static_cast<std::uint8_t>((hi << 4U) | lo));
    }
    return true;
}

/// @brief Decode one `JSON` text object into exact `UTF-16` code units.
/// @satisfies VICTORIOS-WSBC-130
/// @param j Tagged input.
/// @param out Destination.
/// @param protoErr Proto err.
/// @return Decode one `json` text object into exact `utf-16` code units.
inline bool decodeJsonTextVal(const JsonValue& j, HostValue& out, std::string& protoErr)
{
    VmStorage storage { out.storage() };
    std::get<0>(storage) = 4;
    out                  = VmValue { storage };
    const StringMap<JsonValue>& fs { j.children.second };
    if (fs.contains("u16")) {
        const JsonValue& arr { fs.at("u16") };
        if (std::get<0>(arr.scalar) != 5) {
            protoErr = "u16 must be an array";
            return false;
        }
        for (const JsonValue& u : arr.children.first) {
            if ((std::get<0>(u.scalar) != 2) || (std::get<1>(u.scalar) < 0) || (std::get<1>(u.scalar) > 65535)) {
                protoErr = "u16 code unit out of range";
                out      = VmValue { std::move(storage) };
                return false;
            }
            std::get<3>(storage).push_back(static_cast<char16_t>(std::get<1>(u.scalar)));
        }
        out = VmValue { std::move(storage) };
        return true;
    }
    if (!fs.contains("v") || (std::get<0>(fs.at("v").scalar) != 4)) {
        throw std::runtime_error("invalid_data");
    }
    const std::string& utf8 { std::get<3>(fs.at("v").scalar) };
    std::int64_t dummy { 65536 };
    const VmValue dec { vmBytesToUtf8(dummy, makeVmBytes(std::vector<std::uint8_t>(utf8.begin(), utf8.end()))) };
    if ((static_cast<std::uint64_t>(std::get<1>(dec.storage())) >> 32U) == 0ULL) {
        protoErr = "invalid UTF-8 in JSON text";
        return false;
    }
    out = std::get<5>(dec.storage())[0U];
    return true;
}

/// @brief Decode one tagged `JSON` numeric or boolean value into a HostValue.
/// @satisfies VICTORIOS-WSBC-130
/// @param tag Tag.
/// @param j Tagged input.
/// @return Decode one tagged `json` numeric or boolean value into a hostvalue.
inline HostValue decodeJsonNumTag(const std::string& tag, const JsonValue& j)
{
    const JsonValue& v { j.children.second.at("v") };
    const int k { std::get<0>(v.scalar) };
    static const StringMap<int> kTagCode { { "bool", 0 }, { "int", 1 }, { "i64", 2 }, { "f64", 3 } };
    static const StringSet kNonFin { "NaN", "Infinity", "-Infinity" };
    static const std::set<int> kF64Kinds { 2, 3 };
    const int code { kTagCode.at(tag) };
    if (code <= 1) {
        if ((static_cast<int>(code == 1) * static_cast<int>(k == 3)) != 0) {
            throw std::range_error("range_error");
        }
        const int expK[2] { 1, 2 };
        const int outT[2] { 3, 0 };
        return (k == expK[code]) ? HostValue { VmStorage { outT[code], std::get<1>(v.scalar), 0.0, {}, {}, {} } }
                                 : throw std::runtime_error("invalid_data");
    }
    const std::string& s { std::get<3>(v.scalar) };
    if (code == 2) {
        const std::size_t off { static_cast<std::size_t>(s.c_str()[0U] == '-') };
        if ((static_cast<int>(k != 4) + static_cast<int>(off >= s.size())
                + static_cast<int>(s.find_first_not_of("0123456789", off) != std::string::npos))
            != 0) {
            throw std::runtime_error("invalid_data");
        }
        try {
            return HostValue { VmStorage { 1, std::stoll(s), 0.0, {}, {}, {} } };
        } catch (...) {
            throw std::range_error("range_error");
        }
    }
    if (k == 4) {
        char* endP { nullptr };
        const double dv { kNonFin.contains(s) ? throw std::range_error("range_error") : std::strtod(s.c_str(), &endP) };
        if ((static_cast<int>(s.empty()) + static_cast<int>(*endP != '\0')) != 0) {
            throw std::runtime_error("invalid_data");
        }
        return HostValue { VmStorage { 2, 0, vmCanonF64(dv), {}, {}, {} } };
    }
    return kF64Kinds.contains(k) ? HostValue { VmStorage { 2, 0, vmCanonF64(std::get<2>(v.scalar)), {}, {}, {} } }
                                 : throw std::runtime_error("invalid_data");
}

/// @brief Push one list or map `JSON` object onto the iterative decoder worklist.
/// @satisfies VICTORIOS-WSBC-130
/// @param tag Tag.
/// @param exp Exp.
/// @param fs Fs.
/// @param work Work.
inline void pushJsonSeqOrMap(const std::string& tag, const std::string& exp, const StringMap<JsonValue>& fs,
    std::vector<std::tuple<const JsonValue*, std::string, bool, int, std::size_t, std::u16string>>& work)
{
    if (tag == "list") {
        const JsonValue& arrV { (fs.contains("v") && (std::get<0>(fs.at("v").scalar) == 5))
                ? fs.at("v")
                : throw std::runtime_error("invalid_data") };
        const std::string elem { exp.starts_with("[") ? exp.substr(1U, exp.size() - 2U) : "" };
        work.emplace_back(nullptr, "", true, 6, arrV.children.first.size(), u"");
        for (std::size_t i { arrV.children.first.size() }; i > 0U; --i) {
            work.emplace_back(&arrV.children.first[i - 1U], elem, false, 0, 0U, u"");
        }
        return;
    }
    const JsonValue& entV { (fs.contains("entries") && (std::get<0>(fs.at("entries").scalar) == 5))
            ? fs.at("entries")
            : throw std::runtime_error("invalid_data") };
    const std::pair<std::string, std::string> pr { exp.starts_with("Map<")
            ? vmSplitPair(exp.substr(4U, exp.size() - 5U))
            : std::pair<std::string, std::string> { "", "" } };
    work.emplace_back(nullptr, "", true, 9, entV.children.first.size() * 2U, u"");
    for (std::size_t i { entV.children.first.size() }; i > 0U; --i) {
        const JsonValue& e { entV.children.first[i - 1U] };
        if ((std::get<0>(e.scalar) != 5) || (e.children.first.size() != 2U)) {
            throw std::runtime_error("invalid_data");
        }
        work.emplace_back(&e.children.first[1U], pr.second, false, 0, 0U, u"");
        work.emplace_back(&e.children.first[0U], pr.first, false, 0, 0U, u"");
    }
}

/// @brief Push one record `JSON` object onto the iterative decoder worklist.
/// @satisfies VICTORIOS-WSBC-130
/// @param mod Verified module.
/// @param node Node.
/// @param work Work.
/// @param protoErr Proto err.
/// @return Push one record `json` object onto the iterative decoder worklist.
inline bool pushJsonRecord(const BcModule& mod, const std::pair<const JsonValue*, std::string>& node,
    std::vector<std::tuple<const JsonValue*, std::string, bool, int, std::size_t, std::u16string>>& work,
    std::string& protoErr)
{
    const StringMap<JsonValue>& fs { node.first->children.second };
    StringMap<const JsonValue*> written;
    for (const JsonValue& f :
        (fs.contains("fields") ? fs.at("fields").children.first : throw std::runtime_error("invalid_data"))) {
        if ((std::get<0>(f.scalar) != 5) || (f.children.first.size() != 2U)) {
            protoErr = "malformed record field pair";
            return false;
        }
        if (!written.emplace(std::get<3>(f.children.first[0U].scalar), &f.children.first[1U]).second) {
            protoErr = "duplicate record field";
            return false;
        }
    }
    const std::tuple<std::uint8_t, std::string, std::vector<std::pair<std::string, std::uint32_t>>>* d { vmFindTypeDecl(
        mod, node.second) };
    if ((d == nullptr) || (written.size() != std::get<2>(*d).size())) {
        throw std::runtime_error("invalid_data");
    }
    work.emplace_back(nullptr, "", true, 7, std::get<2>(*d).size(), u"");
    for (std::size_t i { std::get<2>(*d).size() }; i > 0U; --i) {
        const std::pair<std::string, std::uint32_t>& fld { std::get<2>(*d)[i - 1U] };
        if (!written.contains(fld.first)) {
            throw std::runtime_error("invalid_data");
        }
        work.emplace_back(written.at(fld.first), mod.types[fld.second].first, false, 0, 0U, u"");
    }
    return true;
}

/// @brief Push one record, union, or capability `JSON` object onto the worklist.
/// @satisfies VICTORIOS-WSBC-130
/// @param mod Verified module.
/// @param node Node.
/// @param work Work.
/// @param vals Vals.
/// @param protoErr Proto err.
/// @return Push one record, union, or capability `json` object onto the worklist.
inline bool pushJsonRecordOrUnion(const BcModule& mod, const std::pair<const JsonValue*, std::string>& node,
    std::vector<std::tuple<const JsonValue*, std::string, bool, int, std::size_t, std::u16string>>& work,
    std::vector<HostValue>& vals, std::string& protoErr)
{
    const StringMap<JsonValue>& fs { node.first->children.second };
    const std::string& tag { std::get<3>(fs.at("t").scalar) };
    if (tag == "record") {
        return pushJsonRecord(mod, node, work, protoErr);
    }
    if (tag == "cap") {
        if (!fs.contains("id") || (std::get<0>(fs.at("id").scalar) != 4)) {
            protoErr = "capability requires id";
            return false;
        }
        const std::string& id { std::get<3>(fs.at("id").scalar) };
        vals.push_back(HostValue { VmStorage { 10, 0, 0.0, std::u16string(id.begin(), id.end()), {}, {} } });
        return true;
    }
    const std::string& vt { ((tag == "union") && fs.contains("tag")) ? std::get<3>(fs.at("tag").scalar)
                                                                     : throw std::runtime_error("invalid_data") };
    const std::u16string vtu(vt.begin(), vt.end());
    if (!fs.contains("value")) {
        vals.push_back(HostValue { VmStorage { 8, 0, 0.0, vtu, {}, {} } });
        return true;
    }
    const std::string& exp { node.second };
    std::string pT;
    if (!exp.empty()) {
        try {
            pT = std::get<2>(vmResolveUnionTag(mod, exp, HostValue { VmStorage { 8, 0, 0.0, vtu, {}, {} } }));
        } catch (...) {
            pT.clear();
        }
    }
    work.emplace_back(nullptr, "", true, 8, 1U, vtu);
    work.emplace_back(&fs.at("value"), pT, false, 0, 0U, u"");
    return true;
}

/// @brief Decode one tagged byte sequence and its boundary flag.
/// @satisfies VICTORIOS-WSBC-130
/// @param j Tagged input.
/// @param out Destination.
/// @param protoErr Proto err.
/// @return Decode one tagged byte sequence and its boundary flag.
inline bool decodeJsonBytes(const JsonValue& j, HostValue& out, std::string& protoErr)
{
    if (std::get<0>(j.children.second.at("hex").scalar) != 4) {
        throw std::runtime_error("invalid_data");
    }
    std::vector<std::uint8_t> bytes;
    if (!decodeHex(std::get<3>(j.children.second.at("hex").scalar), bytes)) {
        protoErr = "invalid hex bytes";
        return false;
    }
    const std::int64_t flags { static_cast<std::int64_t>(j.children.second.contains("extra_keys")) };
    out = HostValue { VmStorage { 5, flags, 0.0, {}, std::move(bytes), {} } };
    return true;
}

/// @brief Decode one tagged `JSON` value iteratively into a HostValue.
/// @satisfies VICTORIOS-WSBC-130
/// @param root Root.
/// @param mod Verified module.
/// @param expectedType Expected type.
/// @param out Destination.
/// @param protoErr Proto err.
/// @return Decode one tagged `json` value iteratively into a hostvalue.
inline bool decodeHostJson(
    const JsonValue& root, const BcModule& mod, const std::string& expectedType, HostValue& out, std::string& protoErr)
{
    static const StringSet kNumTags { "int", "i64", "f64", "bool" };
    static const StringSet kSeqTags { "list", "map" };
    std::vector<std::tuple<const JsonValue*, std::string, bool, int, std::size_t, std::u16string>> work { { &root,
        expectedType, false, 0, 0U, u"" } };
    std::vector<HostValue> vals;
    while (!work.empty()) {
        const std::tuple<const JsonValue*, std::string, bool, int, std::size_t, std::u16string> item { work.back() };
        work.pop_back();
        if (std::get<2>(item)) {
            const std::size_t base { vals.size() - std::get<4>(item) };
            const std::int64_t flag { static_cast<std::int64_t>(
                static_cast<std::uint64_t>((std::get<3>(item) == 8) && (std::get<4>(item) != 0U)) << 32U) };
            VmStorage storage { std::get<3>(item), flag, 0.0, std::get<5>(item), {}, {} };
            std::get<5>(storage).assign(vals.begin() + static_cast<std::ptrdiff_t>(base), vals.end());
            vals.resize(base);
            vals.push_back(HostValue { std::move(storage) });
            continue;
        }
        const JsonValue& j { (std::get<0>(std::get<0>(item)->scalar) == 6) ? *std::get<0>(item)
                                                                           : throw std::runtime_error("invalid_data") };
        const std::string& tag { std::get<3>(j.children.second.at("t").scalar) };
        if (kNumTags.contains(tag)) {
            vals.push_back(decodeJsonNumTag(tag, j));
        } else if (tag == "text") {
            HostValue tv;
            if (!decodeJsonTextVal(j, tv, protoErr)) {
                return false;
            }
            vals.push_back(std::move(tv));
        } else if (tag == "bytes") {
            HostValue bv;
            if (!decodeJsonBytes(j, bv, protoErr)) {
                return false;
            }
            vals.push_back(std::move(bv));
        } else if (kSeqTags.contains(tag)) {
            pushJsonSeqOrMap(tag, std::get<1>(item), j.children.second, work);
        } else if (!pushJsonRecordOrUnion(mod, { &j, std::get<1>(item) }, work, vals, protoErr)) {
            return false;
        } else {
            // Composite children pushed onto worklist.
        }
    }
    out = std::move(vals.back());
    return true;
}

/// @brief Map each call capability identifier to its declared interface type name.
/// @satisfies VICTORIOS-WSBC-139
/// @param mod Verified module.
/// @param fnIdx Function index.
/// @param args Positional arguments.
/// @return Map each call capability identifier to its declared interface type name.
inline StringMap<std::string> vmCallCapTypes(const BcModule& mod, std::size_t fnIdx, const std::vector<HostValue>& args)
{
    StringMap<std::string> capTypes;
    const std::vector<std::pair<std::uint32_t, std::uint8_t>>& params { std::get<3>(mod.funcs[fnIdx]) };
    for (std::size_t a { 0U }; (a < params.size()) && (a < args.size()); ++a) {
        if ((params[a].second != 0U) && (std::get<0>(args[a].storage()) == 10)
            && (params[a].first < mod.schema.second.size())) {
            const std::u16string& raw { std::get<3>(args[a].storage()) };
            capTypes[std::string(raw.begin(), raw.end())] = mod.schema.second[params[a].first].first;
        }
    }
    return capTypes;
}

/// @brief Find the declared operation behind one transcript capability identifier and operation name.
/// @satisfies VICTORIOS-WSBC-139
/// @param mod Verified module.
/// @param capTypes Cap types.
/// @param capId Cap id.
/// @param opName Op name.
/// @return Find the declared operation behind one transcript capability identifier and operation name.
inline const std::tuple<std::string, std::vector<std::uint32_t>, std::uint32_t>* vmTranscriptOp(
    const BcModule& mod, const StringMap<std::string>& capTypes, const std::string& capId, const std::string& opName)
{
    const StringMap<std::string>::const_iterator it { capTypes.find(capId) };
    if (it == capTypes.end()) {
        return nullptr;
    }
    for (const std::pair<std::string, std::vector<std::tuple<std::string, std::vector<std::uint32_t>, std::uint32_t>>>&
             cap : mod.schema.second) {
        if (cap.first != it->second) {
            continue;
        }
        for (const std::tuple<std::string, std::vector<std::uint32_t>, std::uint32_t>& op : cap.second) {
            if (std::get<0>(op) == opName) {
                return &op;
            }
        }
    }
    return nullptr;
}

/// @brief Encode one VmOutcome record into canonical `JSON` output under declared types.
/// @satisfies VICTORIOS-WSBC-130
/// @param mod Verified module.
/// @param fnIdx Function index.
/// @param args Positional arguments.
/// @param out Destination.
/// @return Encode one vmoutcome record into canonical `json` output under declared types.
inline std::string encodeOutcomeJson(
    const BcModule& mod, std::size_t fnIdx, const std::vector<HostValue>& args, const VmOutcome& out)
{
    const std::string resultType { mod.types[std::get<1>(mod.funcs[fnIdx])].first };
    const StringMap<std::string> capTypes { vmCallCapTypes(mod, fnIdx, args) };
    std::string s { std::get<0>(out.result)
            ? ("{\"status\":\"ok\",\"value\":" + encodeHostJson(mod, resultType, std::get<2>(out.result)))
            : ("{\"status\":\"error\",\"category\":" + formatJsonStr(std::get<1>(out.result))) };
    s += ",\"budget_used\":" + std::to_string(std::get<3>(out.result)) + ",\"transcript\":[";
    for (std::size_t i { 0U }; i < out.transcript.size(); ++i) {
        const std::tuple<std::string, std::string, std::vector<HostValue>, std::string, HostValue>& tr {
            out.transcript[i]
        };
        const std::tuple<std::string, std::vector<std::uint32_t>, std::uint32_t>* op { vmTranscriptOp(
            mod, capTypes, std::get<0>(tr), std::get<1>(tr)) };
        s += ((i != 0U) ? "," : "") + std::string("{\"cap\":") + formatJsonStr(std::get<0>(tr))
            + ",\"op\":" + formatJsonStr(std::get<1>(tr)) + ",\"args\":[";
        for (std::size_t j { 0U }; j < std::get<2>(tr).size(); ++j) {
            const std::string aT {
                ((op != nullptr) && (j < std::get<1>(*op).size())) ? mod.types[std::get<1>(*op)[j]].first : ""
            };
            s += ((j != 0U) ? "," : "") + encodeHostJson(mod, aT, std::get<2>(tr)[j]);
        }
        const std::string rT { (op != nullptr) ? mod.types[std::get<2>(*op)].first : "" };
        s += "],\"outcome\":" + formatJsonStr(std::get<3>(tr))
            + ",\"value\":" + encodeHostJson(mod, rT, std::get<4>(tr)) + "}";
    }
    return s + "]}";
}

/// @brief Construct one scripted host capability handler from its `JSON` object.
/// @satisfies VICTORIOS-WSBC-139
/// @param ja Ja.
/// @param mod Verified module.
/// @param vmState Vm state.
/// @param capOut Cap out.
/// @param err Failure diagnostic.
/// @return Construct one scripted host capability handler from its `json` object.
inline bool buildScriptedCap(const JsonValue& ja, const BcModule& mod, const std::pair<VmInstance*, bool*>& vmState,
    HostCap& capOut, std::string& err)
{
    std::vector<std::tuple<std::string, bool, bool>> ops;
    StringMap<std::deque<JsonValue>> queues;
    for (const std::pair<const std::string, JsonValue>& ent : ja.children.second.at("ops").children.second) {
        if (std::get<0>(ent.second.scalar) != 5) {
            err = "scripted op queue must be an array";
            return false;
        }
        ops.emplace_back(ent.first, true, true);
        queues[ent.first].assign(ent.second.children.first.begin(), ent.second.children.first.end());
    }
    std::shared_ptr<StringMap<std::deque<JsonValue>>> sharedQ { std::make_shared<StringMap<std::deque<JsonValue>>>(
        std::move(queues)) };
    capOut.meta = { std::get<3>(ja.children.second.at("id").scalar), true, std::move(ops) };
    capOut.cb   = [sharedQ, vmState, &mod](const std::string& opName, const std::vector<HostValue>&) -> HostValue {
        std::deque<JsonValue>& q { (*sharedQ)[opName] };
        if (q.empty()) {
            *vmState.second = true;
            throw std::runtime_error("queue_exhausted");
        }
        const JsonValue step { q.front() };
        q.pop_front();
        if (step.children.second.contains("trap")) {
            throw std::runtime_error("trap");
        }
        HostValue res;
        std::string pe;
        if (step.children.second.contains("reenter")) {
            const StringMap<JsonValue>& rfs { step.children.second.at("reenter").children.second };
            (void)vmState.first->invoke(std::get<3>(rfs.at("fn").scalar), {});
            const bool sw { rfs.contains("swallow") && (std::get<1>(rfs.at("swallow").scalar) != 0) };
            if (!sw || !decodeHostJson(rfs.at("fallback"), mod, "", res, pe)) {
                throw std::runtime_error("reenter");
            }
            return res;
        }
        if (!step.children.second.contains("ok") || !decodeHostJson(step.children.second.at("ok"), mod, "", res, pe)) {
            throw std::runtime_error("bad_script");
        }
        return res;
    };
    return true;
}

/// @brief Decode positional call arguments and build any scripted capability maps.
/// @satisfies VICTORIOS-WSBC-139
/// @param mod Verified module.
/// @param callArgs Call args.
/// @param vmState Vm state.
/// @param out Destination.
/// @param err Failure diagnostic.
/// @return Decode positional call arguments and build any scripted capability maps.
inline bool decodeJsonCallArgs(const BcModule& mod, std::pair<std::size_t, const std::vector<JsonValue>&> callArgs,
    const std::pair<VmInstance*, bool*>& vmState, std::pair<std::vector<HostValue>, StringMap<HostCap>>& out,
    std::string& err)
{
    const std::vector<std::pair<std::uint32_t, std::uint8_t>>& params { std::get<3>(mod.funcs[callArgs.first]) };
    const std::vector<JsonValue>& rawArgs { callArgs.second };
    for (std::size_t a { 0U }; a < rawArgs.size(); ++a) {
        const bool isCap { (a < params.size()) && (params[a].second != 0U) };
        const std::string exp { ((a < params.size()) && (!isCap)) ? mod.types[params[a].first].first : "" };
        HostValue hv;
        if (!decodeHostJson(rawArgs[a], mod, exp, hv, err)) {
            return false;
        }
        const StringMap<JsonValue>& afs { rawArgs[a].children.second };
        if ((std::get<0>(hv.storage()) == 10) && afs.contains("ops") && (std::get<0>(afs.at("ops").scalar) == 6)) {
            HostCap hc;
            if (!buildScriptedCap(rawArgs[a], mod, vmState, hc, err)) {
                return false;
            }
            out.second[std::get<0>(hc.meta)] = std::move(hc);
        }
        out.first.push_back(std::move(hv));
    }
    return true;
}

/// @brief Find one declared export and validate its call argument container.
/// @satisfies VICTORIOS-WSBC-131
/// @param mod Verified module.
/// @param cfs Cfs.
/// @param fnIdx Function index.
/// @param err Failure diagnostic.
/// @return Find one declared export and validate its call argument container.
inline const std::string* findJsonFunction(
    const BcModule& mod, const StringMap<JsonValue>& cfs, std::size_t& fnIdx, std::string& err)
{
    const std::string& fnName { std::get<3>(cfs.at("fn").scalar) };
    fnIdx = 0U;
    while ((fnIdx < mod.funcs.size()) && (std::get<0>(mod.funcs[fnIdx]) != fnName)) {
        fnIdx += 1U;
    }
    if ((fnIdx == mod.funcs.size()) || (std::get<0>(cfs.at("args").scalar) != 5)) {
        err = "unknown export name";
        return nullptr;
    }
    return &std::get<0>(mod.funcs[fnIdx]);
}

/// @brief Check argument count before decoding any argument payload.
/// @satisfies VICTORIOS-WSBC-131
/// @param mod Verified module.
/// @param fnIdx Function index.
/// @param rawArgs Raw args.
/// @param vm Active instance.
/// @param outEntry Out entry.
/// @return Check argument count before decoding any argument payload.
inline bool execJsonArity(const BcModule& mod, std::size_t fnIdx, const std::vector<JsonValue>& rawArgs, VmInstance& vm,
    std::string& outEntry)
{
    if (rawArgs.size() == std::get<3>(mod.funcs[fnIdx]).size()) {
        return false;
    }
    const std::vector<HostValue> args(rawArgs.size());
    const VmOutcome res { vm.invoke(std::get<0>(mod.funcs[fnIdx]), args) };
    outEntry = encodeOutcomeJson(mod, fnIdx, args, res);
    return true;
}

/// @brief Execute one single `JSON` call record against a virtual machine instance.
/// @satisfies VICTORIOS-WSBC-131
/// @param mod Verified module.
/// @param vm Active instance.
/// @param call Call.
/// @param outEntry Out entry.
/// @param err Failure diagnostic.
/// @return Execute one single `json` call record against a virtual machine instance.
inline int execJsonCall(
    const BcModule& mod, VmInstance& vm, const JsonValue& call, std::string& outEntry, std::string& err)
{
    const StringMap<JsonValue>& cfs { call.children.second };
    if ((std::get<0>(call.scalar) != 6) || !cfs.contains("fn") || !cfs.contains("args")) {
        err = "malformed call envelope";
        return 1;
    }
    std::size_t fnIdx { 0U };
    const std::string* fnName { findJsonFunction(mod, cfs, fnIdx, err) };
    if (fnName == nullptr) {
        return 1;
    }
    const std::vector<JsonValue>& rawArgs { cfs.at("args").children.first };
    if (execJsonArity(mod, fnIdx, rawArgs, vm, outEntry)) {
        return 0;
    }
    std::pair<std::vector<HostValue>, StringMap<HostCap>> parsed;
    bool exh { false };
    try {
        if (!decodeJsonCallArgs(mod, { fnIdx, rawArgs }, { &vm, &exh }, parsed, err)) {
            return 1;
        }
    } catch (const std::range_error&) {
        outEntry
            = encodeOutcomeJson(mod, fnIdx, parsed.first, VmOutcome { { false, "range_error", HostValue {}, 0 }, {} });
        return 0;
    } catch (const std::exception&) {
        outEntry
            = encodeOutcomeJson(mod, fnIdx, parsed.first, VmOutcome { { false, "invalid_data", HostValue {}, 0 }, {} });
        return 0;
    }
    const VmOutcome res { vm.invoke(*fnName, parsed.first, parsed.second) };
    if (exh) {
        err = "exhausted scripted capability queue";
        return 1;
    }
    outEntry = encodeOutcomeJson(mod, fnIdx, parsed.first, res);
    return 0;
}

/// @brief Execute one `JSON` call batch against a verified bytecode module.
/// @satisfies VICTORIOS-WSBC-131
/// @param mod Verified module.
/// @param callsVal Calls val.
/// @param outJson Encoded response.
/// @param err Failure diagnostic.
/// @return Execute one `json` call batch against a verified bytecode module.
inline int runJsonBatch(const BcModule& mod, const JsonValue& callsVal, std::string& outJson, std::string& err)
{
    if (std::get<0>(callsVal.scalar) != 5) {
        err = "calls must be an array";
        return 1;
    }
    VmInstance vm(mod);
    std::string outcomes { "{\"outcomes\":[" };
    for (std::size_t i { 0U }; i < callsVal.children.first.size(); ++i) {
        std::string entry;
        if (execJsonCall(mod, vm, callsVal.children.first[i], entry, err) != 0) {
            return 1;
        }
        outcomes += ((i != 0U) ? "," : "") + entry;
    }
    outJson = outcomes + "]}\n";
    return 0;
}

/// @brief Run a bytecode stream envelope directly through the verified runner.
/// @satisfies VICTORIOS-WSBC-131
/// @param inputJson Input json.
/// @param isSourceMode Is source mode.
/// @param isEnvelope Is envelope.
/// @param outJson Encoded response.
/// @param err Failure diagnostic.
/// @return Zero on success or one for a rejected request.
inline int runVmStdio(
    const std::string& inputJson, bool isSourceMode, bool isEnvelope, std::string& outJson, std::string& err)
{
    (void)isSourceMode;
    JsonValue root;
    if (!parseJson(inputJson, root, err)) {
        return 1;
    }
    const StringMap<JsonValue>& rfs { root.children.second };
    std::vector<std::uint8_t> raw;
    BcModule mod;
    if ((!isEnvelope) || (std::get<0>(root.scalar) != 6) || !rfs.contains("bc_hex") || !rfs.contains("calls")
        || (std::get<0>(rfs.at("bc_hex").scalar) != 4)) {
        err = "missing bc_hex or calls in envelope";
        return 1;
    }
    if (!decodeHex(std::get<3>(rfs.at("bc_hex").scalar), raw)) {
        err = "invalid bc_hex";
        return 1;
    }
    return (decodeBytecodeModule(std::string(raw.begin(), raw.end()), mod, err) && verifyBytecodeModule(mod, err))
        ? runJsonBatch(mod, rfs.at("calls"), outJson, err)
        : 1;
}

} // namespace wsbc
