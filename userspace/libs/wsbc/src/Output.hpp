#pragma once

#include "Execute.hpp"
#include <array>
#include <charconv>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <map>
#include <stdexcept>
#include <string>
#include <system_error>
#include <tuple>
#include <utility>
#include <vector>

/// Warspite bytecode verification and execution.
namespace wsbc {

/// @brief Format one finite binary64 value with a shortest round-trip token.
/// @satisfies VICTORIOS-WSBC-133
/// @param value Value.
/// @return Format one finite binary64 value with a shortest round-trip token.
inline std::string formatJsonF64(double value)
{
    if (!std::isfinite(value)) {
        throw std::range_error("range_error");
    }
    const double canonical { (std::fpclassify(value) == FP_ZERO) ? 0.0 : value };
    std::array<char, 64> buffer {};
    const std::to_chars_result result { std::to_chars(
        buffer.data(), buffer.data() + buffer.size(), canonical, std::chars_format::general) };
    if (result.ec != std::errc {}) {
        throw std::runtime_error("invalid_data");
    }
    return std::string(buffer.data(), result.ptr);
}

/// @brief Format the active scalar payload of one host value.
/// @satisfies VICTORIOS-WSBC-133
/// @param value Value.
/// @return Format the active scalar payload of one host value.
inline std::string formatJsonScalar(const VmValue& value)
{
    switch (std::get<0>(value.storage())) {
    case 0:
    case 1:
        return std::to_string(std::get<1>(value.storage()));
    case 2:
        return formatJsonF64(std::get<2>(value.storage()));
    case 3:
        return (std::get<1>(value.storage()) != 0) ? "true" : "false";
    default:
        throw std::runtime_error("invalid_data");
    }
}

/// @brief Escape one `UTF-8` string as a canonical `JSON` string literal.
/// @satisfies VICTORIOS-WSBC-133
/// @param s Input sequence.
/// @return Escape one `utf-8` string as a canonical `json` string literal.
inline std::string formatJsonStr(const std::string& s)
{
    static const std::map<char, const char*> kEsc { { '"', "\\\"" }, { '\\', "\\\\" }, { '\n', "\\n" }, { '\r', "\\r" },
        { '\t', "\\t" }, { '\b', "\\b" }, { '\f', "\\f" } };
    static const char kHex[] { "0123456789abcdef" };
    std::string out { "\"" };
    for (const char raw : s) {
        const unsigned char ch { static_cast<unsigned char>(raw) };
        if (kEsc.contains(raw)) {
            out += kEsc.at(raw);
        } else if (ch < 0x20U) {
            const std::uint32_t byte { static_cast<std::uint32_t>(ch) };
            out += "\\u00";
            out.push_back(kHex[(byte >> 4U) & 0x0FU]);
            out.push_back(kHex[byte & 0x0FU]);
        } else {
            out.push_back(raw);
        }
    }
    return out + "\"";
}

/// @brief Push one composite value's children onto the iterative encoder worklist with declared types.
/// @satisfies VICTORIOS-WSBC-133
/// @param mod Verified module.
/// @param tn Canonical type name.
/// @param v Input value.
/// @param out Destination.
/// @param work Work.
inline void encodeHostComposite(const BcModule& mod, const std::string& tn, const HostValue& v, std::string& out,
    std::vector<std::tuple<const HostValue*, int, std::string>>& work)
{
    static const char* const kHead[5] { "{\"t\":\"list\",\"v\":[", "{\"t\":\"record\",\"fields\":[", "",
        "{\"t\":\"map\",\"entries\":[", "" };
    static const int kOpen[5] { 7, 6, 7, 3, 7 };
    static const int kClose[5] { 7, 4, 7, 4, 7 };
    static const int kKey[5] { 7, 7, 7, 0, 7 };
    static const int kKeySep[5] { 7, 7, 7, 1, 7 };
    static const std::size_t kStride[5] { 1U, 1U, 1U, 2U, 1U };
    const int kind { std::get<0>(v.storage()) };
    const std::vector<HostValue>& kids { std::get<5>(v.storage()) };
    const std::size_t slot { static_cast<std::size_t>(kind - 6) };
    const std::size_t n { kids.size() / kStride[slot] };
    const std::tuple<std::uint8_t, std::string, std::vector<std::pair<std::string, std::uint32_t>>>* decl {
        (kind == 7) ? vmFindTypeDecl(mod, tn) : nullptr
    };
    if ((kind == 7) && ((decl == nullptr) || (std::get<2>(*decl).size() != n))) {
        throw std::runtime_error("invalid_data");
    }
    const std::string elem { tn.starts_with("[") ? tn.substr(1U, tn.size() - 2U) : "" };
    const std::pair<std::string, std::string> pr { tn.starts_with("Map<")
            ? vmSplitPair(tn.substr(4U, tn.size() - 5U))
            : std::pair<std::string, std::string> { "", "" } };
    out += kHead[slot];
    work.emplace_back(nullptr, 2, "");
    for (std::size_t i { n }; i > 0U; --i) {
        const std::size_t idx { i - 1U };
        const std::size_t base { idx * kStride[slot] };
        work.emplace_back(nullptr, kClose[slot], "");
        work.emplace_back(&kids[base + static_cast<std::size_t>(kind == 9)], 0,
            (kind == 7) ? mod.types[std::get<2>(*decl)[idx].second].first : ((kind == 9) ? pr.second : elem));
        work.emplace_back(nullptr, kKeySep[slot], "");
        work.emplace_back(&kids[base], kKey[slot], pr.first);
        work.emplace_back(nullptr, kOpen[slot], (kind == 7) ? std::get<2>(*decl)[idx].first : "");
        if (i > 1U) {
            work.emplace_back(nullptr, 1, "");
        }
    }
}

/// @brief Encode a byte vector as hexadecimal digits.
/// @satisfies VICTORIOS-WSBC-133
/// @param v Byte vector.
/// @param out JSON destination.
inline void appendBytes(const HostValue& v, std::string& out)
{
    static const char kHexDigits[] { "0123456789abcdef" };
    out += "{\"t\":\"bytes\",\"hex\":\"";
    for (const std::uint8_t byte : std::get<4>(v.storage())) {
        out.push_back(kHexDigits[(static_cast<std::uint32_t>(byte) >> 4U) & 0x0FU]);
        out.push_back(kHexDigits[static_cast<std::uint32_t>(byte) & 0x0FU]);
    }
    out += "\"}";
}

/// @brief Encode one HostValue iteratively as canonical tagged `JSON` under its declared type name.
/// @satisfies VICTORIOS-WSBC-133
/// @param mod Verified module.
/// @param tn Canonical type name.
/// @param root Root.
/// @return Encode one hostvalue iteratively as canonical tagged `json` under its declared type name.
inline std::string encodeHostJson(const BcModule& mod, const std::string& tn, const HostValue& root)
{
    static const char* const kModeTok[8] { "", ",", "]}", "[", "]", "}", "", "" };
    static const char* const kSep[2] { "", "," };
    static const char* const kUSuf[2] { "}", ",\"value\":" };
    std::string out;
    std::vector<std::tuple<const HostValue*, int, std::string>> work { { &root, 0, tn } };
    while (!work.empty()) {
        const std::tuple<const HostValue*, int, std::string> cur { work.back() };
        work.pop_back();
        if (std::get<1>(cur) != 0) {
            out += (std::get<1>(cur) == 6) ? ("[" + formatJsonStr(std::get<2>(cur)) + ",") : kModeTok[std::get<1>(cur)];
            continue;
        }
        const HostValue& v { *std::get<0>(cur) };
        const std::string& vT { std::get<2>(cur) };
        if (std::get<0>(v.storage()) <= 3) {
            static const char* const kPre[4] { "{\"t\":\"int\",\"v\":", "{\"t\":\"i64\",\"v\":\"",
                "{\"t\":\"f64\",\"v\":", "{\"t\":\"bool\",\"v\":" };
            static const char* const kSuf[4] { "}", "\"}", "}", "}" };
            out += kPre[std::get<0>(v.storage())] + formatJsonScalar(v) + kSuf[std::get<0>(v.storage())];
        } else if (std::get<0>(v.storage()) == 4) {
            out += "{\"t\":\"text\",\"u16\":[";
            for (std::size_t i { 0U }; i < std::get<3>(v.storage()).size(); ++i) {
                out += kSep[static_cast<std::size_t>(i != 0U)]
                    + std::to_string(static_cast<std::uint16_t>(std::get<3>(v.storage())[i]));
            }
            out += "]}";
        } else if (std::get<0>(v.storage()) == 5) {
            appendBytes(v, out);
        } else if (std::get<0>(v.storage()) == 8) {
            const bool hp { (static_cast<std::uint64_t>(std::get<1>(v.storage())) >> 32U) != 0ULL };
            out += "{\"t\":\"union\",\"tag\":"
                + formatJsonStr(std::string(std::get<3>(v.storage()).begin(), std::get<3>(v.storage()).end()))
                + kUSuf[static_cast<std::size_t>(hp)];
            if (hp) {
                work.emplace_back(nullptr, 5, "");
                work.emplace_back(&std::get<5>(v.storage())[0U], 0, std::get<2>(vmResolveUnionTag(mod, vT, v)));
            }
        } else {
            encodeHostComposite(mod, vT, v, out, work);
        }
    }
    return out;
}

} // namespace wsbc
