#pragma once

#include "Names.hpp"
#include "Operations.hpp"
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <map>
#include <stdexcept>
#include <string>
#include <string_view>
#include <tuple>
#include <utility>
#include <vector>

/// Warspite bytecode verification and execution.
namespace wsbc {

/// Represent one parsed `JSON` value inside the iterative request parser.
/// @satisfies VICTORIOS-WSBC-129
struct JsonValue final {
    /// Kind code, signed 64-bit payload, floating-point value, and string text.
    /// @satisfies VICTORIOS-WSBC-129
    std::tuple<int, std::int64_t, double, std::string> scalar { 0, 0, 0.0, "" };
    /// Array elements and object key-value entries.
    /// @satisfies VICTORIOS-WSBC-129
    std::pair<std::vector<JsonValue>, StringMap<JsonValue>> children;
};

/// @brief Convert one hexadecimal character into a nibble value 0 to 15.
/// @satisfies VICTORIOS-WSBC-132
/// @param ch Ch.
/// @param out Destination.
/// @return Convert one hexadecimal character into a nibble value 0 to 15.
inline bool jsonHexNib(char ch, std::uint32_t& out)
{
    static const std::string kHex { "0123456789abcdefABCDEF" };
    const std::size_t p { kHex.find(ch) };
    if (p == std::string::npos) {
        return false;
    }
    out = static_cast<std::uint32_t>((p >= 16U) ? (p - 6U) : p);
    return true;
}

/// @brief Skip ASCII `JSON` whitespace characters starting at pos.
/// @satisfies VICTORIOS-WSBC-129
/// @param src Src.
/// @param pos Pos.
inline void skipJsonWs(const std::string& src, std::size_t& pos)
{
    static const std::string kWs { " \n\r\t" };
    while ((pos < src.size()) && (kWs.find(src[pos]) != std::string::npos)) {
        pos += 1U;
    }
}

/// @brief Read four hexadecimal digits as one UTF-16 code unit.
/// @satisfies VICTORIOS-WSBC-132
/// @param src Src.
/// @param pos Pos.
/// @param cp Cp.
/// @return Read four hexadecimal digits as one utf-16 code unit.
inline bool jsonCodeUnit(const std::string& src, std::size_t pos, std::uint32_t& cp)
{
    if ((pos > src.size()) || ((src.size() - pos) < 4U)) {
        return false;
    }
    cp = 0U;
    for (std::size_t k { 0U }; k < 4U; ++k) {
        std::uint32_t d { 0U };
        if (!jsonHexNib(src[pos + k], d)) {
            return false;
        }
        cp = (cp << 4U) | d;
    }
    return true;
}

/// @brief Combine one high surrogate with an immediately following low surrogate.
/// @satisfies VICTORIOS-WSBC-132
/// @param src Src.
/// @param pos Pos.
/// @param cp Cp.
inline void jsonPairEscape(const std::string& src, std::size_t& pos, std::uint32_t& cp)
{
    if ((cp < 0xD800U) || (cp > 0xDBFFU) || (std::string_view(src).substr(pos, 2U) != "\\u")) {
        return;
    }
    std::uint32_t low { 0U };
    if (!jsonCodeUnit(src, pos + 2U, low) || (low < 0xDC00U) || (low > 0xDFFFU)) {
        return;
    }
    cp = 0x10000U + ((cp - 0xD800U) << 10U) + (low - 0xDC00U);
    pos += 6U;
}

/// @brief Append one decoded `JSON` escape sequence starting after backslash.
/// @satisfies VICTORIOS-WSBC-132
/// @param src Src.
/// @param pos Pos.
/// @param out Destination.
/// @param err Failure diagnostic.
/// @return Append one decoded `json` escape sequence starting after backslash.
inline bool jsonDecodeEsc(const std::string& src, std::size_t& pos, std::string& out, std::string& err)
{
    static const std::map<char, char> kEsc { { '"', '"' }, { '\\', '\\' }, { '/', '/' }, { 'n', '\n' }, { 'r', '\r' },
        { 't', '\t' }, { 'b', '\b' }, { 'f', '\f' } };
    if (pos >= src.size()) {
        err = "truncated escape";
        return false;
    }
    const char esc { src[pos++] };
    if (kEsc.contains(esc)) {
        out.push_back(kEsc.at(esc));
        return true;
    }
    std::uint32_t cp { 0U };
    if ((esc != 'u') || !jsonCodeUnit(src, pos, cp)) {
        err = ((esc == 'u') && ((src.size() - pos) >= 4U)) ? "invalid unicode escape" : "invalid escape sequence";
        return false;
    }
    pos += 4U;
    jsonPairEscape(src, pos, cp);
    std::vector<std::uint8_t> utf8;
    vmPushUtf8Cp(utf8, cp);
    out.append(utf8.begin(), utf8.end());
    return true;
}

/// @brief Parse one `JSON` string literal starting at pos into out.
/// @satisfies VICTORIOS-WSBC-129
/// @param src Src.
/// @param pos Pos.
/// @param out Destination.
/// @param err Failure diagnostic.
/// @return Parse one `json` string literal starting at pos into out.
inline bool parseJsonString(const std::string& src, std::size_t& pos, std::string& out, std::string& err)
{
    if ((pos >= src.size()) || (src[pos] != '"')) {
        err = "expected string";
        return false;
    }
    pos += 1U;
    out.clear();
    while (pos < src.size()) {
        const unsigned char c { static_cast<unsigned char>(src[pos++]) };
        if (c == '"') {
            return true;
        }
        if (c < 0x20U) {
            err = "unescaped control character";
            return false;
        }
        if (c == '\\') {
            if (!jsonDecodeEsc(src, pos, out, err)) {
                return false;
            }
            continue;
        }
        out.push_back(static_cast<char>(c));
    }
    err = "unterminated string";
    return false;
}

/// @brief Consume one or more ASCII digits.
/// @satisfies VICTORIOS-WSBC-132
/// @param src Src.
/// @param pos Pos.
/// @return Consume one or more ascii digits.
inline bool jsonDigits(const std::string& src, std::size_t& pos)
{
    const std::size_t start { pos };
    while ((pos < src.size()) && (src[pos] >= '0') && (src[pos] <= '9')) {
        pos += 1U;
    }
    return pos != start;
}

/// @brief Scan the optional sign and integer part of one JSON number.
/// @satisfies VICTORIOS-WSBC-132
/// @param src Src.
/// @param pos Pos.
/// @param err Failure diagnostic.
/// @return Scan the optional sign and integer part of one json number.
inline bool scanJsonInteger(const std::string& src, std::size_t& pos, std::string& err)
{
    if ((pos < src.size()) && (src[pos] == '-')) {
        pos += 1U;
    }
    if (pos >= src.size()) {
        err = "invalid JSON number";
        return false;
    }
    if (src[pos] == '0') {
        pos += 1U;
        return true;
    }
    if ((src[pos] < '1') || (src[pos] > '9')) {
        err = "invalid JSON number";
        return false;
    }
    if (!jsonDigits(src, pos)) {
        err = "invalid JSON number";
        return false;
    }
    return true;
}

/// @brief Scan the optional fraction of one JSON number.
/// @satisfies VICTORIOS-WSBC-132
/// @param src Src.
/// @param pos Pos.
/// @param err Failure diagnostic.
/// @return Scan the optional fraction of one json number.
inline bool scanJsonFraction(const std::string& src, std::size_t& pos, std::string& err)
{
    if ((pos < src.size()) && (src[pos] == '.')) {
        pos += 1U;
        if (!jsonDigits(src, pos)) {
            err = "invalid JSON number";
            return false;
        }
    }
    return true;
}

/// @brief Scan the optional exponent of one JSON number.
/// @satisfies VICTORIOS-WSBC-132
/// @param src Src.
/// @param pos Pos.
/// @param err Failure diagnostic.
/// @return Scan the optional exponent of one json number.
inline bool scanJsonExponent(const std::string& src, std::size_t& pos, std::string& err)
{
    if ((pos < src.size()) && ((src[pos] == 'e') || (src[pos] == 'E'))) {
        pos += 1U;
        if ((pos < src.size()) && ((src[pos] == '+') || (src[pos] == '-'))) {
            pos += 1U;
        }
        if (!jsonDigits(src, pos)) {
            err = "invalid JSON number";
            return false;
        }
    }
    return true;
}

/// @brief Scan one JSON number without converting its token.
/// @satisfies VICTORIOS-WSBC-132
/// @param src Src.
/// @param pos Pos.
/// @param err Failure diagnostic.
/// @return Scan one json number without converting its token.
inline bool scanJsonNumber(const std::string& src, std::size_t& pos, std::string& err)
{
    return scanJsonInteger(src, pos, err) && scanJsonFraction(src, pos, err) && scanJsonExponent(src, pos, err);
}

/// @brief Convert one scanned JSON number and retain its exact token.
/// @satisfies VICTORIOS-WSBC-129
/// @param src Src.
/// @param pos Pos.
/// @param val Val.
/// @param err Failure diagnostic.
/// @return Convert one scanned json number and retain its exact token.
inline bool parseJsonNumber(const std::string& src, std::size_t& pos, JsonValue& val, std::string& err)
{
    const std::size_t start { pos };
    if (!scanJsonNumber(src, pos, err)) {
        return false;
    }
    std::string tok { src.substr(start, pos - start) };
    char* endPtr { nullptr };
    const double dv { std::strtod(tok.c_str(), &endPtr) };
    if (endPtr != (tok.c_str() + tok.size())) {
        err = "invalid JSON number";
        return false;
    }
    std::int64_t iv { 0 };
    int kind { 3 };
    if (tok.find_first_of(".eE") == std::string::npos) {
        try {
            std::size_t used { 0U };
            iv   = std::stoll(tok, &used);
            kind = (used == tok.size()) ? 2 : 3;
        } catch (const std::out_of_range&) {
            kind = 3;
        } catch (const std::invalid_argument&) {
            err = "invalid JSON number";
            return false;
        }
    }
    val.scalar = { kind, iv, dv, std::move(tok) };
    return true;
}

/// @brief Parse one scalar `JSON` number, string, boolean, or null token.
/// @satisfies VICTORIOS-WSBC-129
/// @param src Src.
/// @param pos Pos.
/// @param val Val.
/// @param err Failure diagnostic.
/// @return Parse one scalar `json` number, string, boolean, or null token.
inline bool parseJsonScalar(const std::string& src, std::size_t& pos, JsonValue& val, std::string& err)
{
    const char c { src[pos] };
    if (c == '"') {
        std::get<0>(val.scalar) = 4;
        return parseJsonString(src, pos, std::get<3>(val.scalar), err);
    }
    const std::string_view view { src };
    if ((view.substr(pos, 4U) == "true") || (view.substr(pos, 5U) == "false") || (view.substr(pos, 4U) == "null")) {
        pos += (c == 'f') ? 5U : 4U;
        val.scalar = { static_cast<int>(c != 'n'), static_cast<std::int64_t>(c == 't'), 0.0, "" };
        return true;
    }
    return parseJsonNumber(src, pos, val, err);
}

/// @brief Read one `JSON` object key followed by a colon delimiter.
/// @satisfies VICTORIOS-WSBC-129
/// @param src Src.
/// @param pos Pos.
/// @param key Key.
/// @param err Failure diagnostic.
/// @return Read one `json` object key followed by a colon delimiter.
inline bool readJsonKey(const std::string& src, std::size_t& pos, std::string& key, std::string& err)
{
    skipJsonWs(src, pos);
    if (!parseJsonString(src, pos, key, err)) {
        return false;
    }
    skipJsonWs(src, pos);
    if ((pos >= src.size()) || (src[pos] != ':')) {
        err = "expected colon";
        return false;
    }
    pos += 1U;
    return true;
}

/// @brief Open one `JSON` container or scalar value for the iterative parser.
/// @satisfies VICTORIOS-WSBC-129
/// @param cur Cur.
/// @param stack Stack.
/// @param out Destination.
/// @param err Failure diagnostic.
/// @return Open one `json` container or scalar value for the iterative parser.
inline bool stepJsonValue(std::pair<const std::string&, std::size_t&> cur,
    std::vector<std::tuple<JsonValue, bool, std::string>>& stack, const std::pair<JsonValue&, bool&>& out,
    std::string& err)
{
    if (cur.second >= cur.first.size()) {
        err = "unexpected end of JSON";
        return false;
    }
    const char c { cur.first[cur.second] };
    if ((c != '{') && (c != '[')) {
        out.second = false;
        out.first  = JsonValue {};
        return parseJsonScalar(cur.first, cur.second, out.first, err);
    }
    cur.second += 1U;
    const bool isObj { c == '{' };
    JsonValue box { { isObj ? 6 : 5, 0, 0.0, "" }, {} };
    skipJsonWs(cur.first, cur.second);
    if (stack.size() >= 256U) {
        err = "JSON nesting depth limit exceeded";
        return false;
    }
    if ((cur.second < cur.first.size()) && (cur.first[cur.second] == (isObj ? '}' : ']'))) {
        cur.second += 1U;
        out.first  = std::move(box);
        out.second = false;
        return true;
    }
    std::string key;
    if (isObj && !readJsonKey(cur.first, cur.second, key, err)) {
        return false;
    }
    stack.emplace_back(std::move(box), isObj, std::move(key));
    return true;
}

/// @brief Parse one complete `JSON` document iteratively with maximum depth 256.
/// @satisfies VICTORIOS-WSBC-129
/// @param src Src.
/// @param root Root.
/// @param err Failure diagnostic.
/// @return Parse one complete `json` document iteratively with maximum depth 256.
inline bool parseJson(const std::string& src, JsonValue& root, std::string& err)
{
    std::size_t pos { 0U };
    std::vector<std::tuple<JsonValue, bool, std::string>> stack;
    bool needVal { true };
    for (;;) {
        skipJsonWs(src, pos);
        if (needVal) {
            if (!stepJsonValue({ src, pos }, stack, { root, needVal }, err)) {
                return false;
            }
            continue;
        }
        if (stack.empty()) {
            err = "trailing JSON tokens";
            return pos == src.size();
        }
        std::tuple<JsonValue, bool, std::string>& top { stack.back() };
        const bool isObj { std::get<1>(top) };
        static const char kClose[2] { ']', '}' };
        const char closeCh { kClose[static_cast<std::size_t>(isObj)] };
        if (isObj) {
            if (!std::get<0>(top).children.second.emplace(std::move(std::get<2>(top)), std::move(root)).second) {
                err = "duplicate JSON object key";
                return false;
            }
        } else {
            std::get<0>(top).children.first.push_back(std::move(root));
        }
        const char ch { src.c_str()[pos] };
        pos += static_cast<std::size_t>(ch == ',') + static_cast<std::size_t>(ch == closeCh);
        if (ch == ',') {
            needVal = true;
            if (isObj && !readJsonKey(src, pos, std::get<2>(top), err)) {
                return false;
            }
        } else if (ch == closeCh) {
            root = std::move(std::get<0>(top));
            stack.pop_back();
        } else {
            err = "expected comma or closing delimiter";
            return false;
        }
    }
}

} // namespace wsbc
