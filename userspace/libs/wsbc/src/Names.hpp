#pragma once

#include <algorithm>
#include <array>
#include <bit>
#include <charconv>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <map>
#include <set>
#include <stdexcept>
#include <string>
#include <string_view>

/// Warspite bytecode verification and execution.
namespace wsbc {

/// Compare two strings by byte sequence and length without unsigned subtraction.
/// @satisfies VICTORIOS-WSBC-001
struct StringLess final {
    /// @brief Return whether one string precedes another in canonical byte order.
    /// @satisfies VICTORIOS-WSBC-001
    /// @param left Left.
    /// @param right Right.
    /// @return Whether one string precedes another in canonical byte order.
    bool operator()(const std::string& left, const std::string& right) const
    {
        const std::size_t common { std::min(left.size(), right.size()) };
        const int compared { std::char_traits<char>::compare(left.data(), right.data(), common) };
        return (compared != 0) ? (compared < 0) : (left.size() < right.size());
    }
};

/// Store values in canonical string key order.
/// @satisfies VICTORIOS-WSBC-001
template <typename Value> using StringMap = std::map<std::string, Value, StringLess>;

/// Store unique strings in canonical byte order.
/// @satisfies VICTORIOS-WSBC-001
using StringSet = std::set<std::string, StringLess>;
/// @brief Test whether a character is an ASCII decimal digit.
/// @satisfies VICTORIOS-WSBC-001
/// @param ch Ch.
/// @return Test whether a character is an ascii decimal digit.
inline bool isDigit(char ch)
{
    return (ch >= '0') && (ch <= '9');
}

/// @brief Test whether a character is a lowercase ASCII letter.
/// @satisfies VICTORIOS-WSBC-001
/// @param ch Ch.
/// @return Test whether a character is a lowercase ascii letter.
inline bool isLower(char ch)
{
    return (ch >= 'a') && (ch <= 'z');
}

/// @brief Test whether a character is an uppercase ASCII letter.
/// @satisfies VICTORIOS-WSBC-001
/// @param ch Ch.
/// @return Test whether a character is an uppercase ascii letter.
inline bool isUpper(char ch)
{
    return (ch >= 'A') && (ch <= 'Z');
}

/// @brief Test whether a character can continue a word or numeric candidate token.
/// @satisfies VICTORIOS-WSBC-001
/// @param ch Ch.
/// @return Test whether a character can continue a word or numeric candidate token.
inline bool isWordByte(char ch)
{
    return (ch == '_') || isLower(ch) || isUpper(ch) || isDigit(ch);
}

/// @brief Return true when a token is a valid non-keyword lowercase value name.
/// @satisfies VICTORIOS-WSBC-001
/// @param tok Tok.
/// @return True when a token is a valid non-keyword lowercase value name.
inline bool isLowerName(const std::string& tok)
{
    static const StringSet reserved = { "fn", "let", "var", "if", "else", "for", "in", "return", "true", "false", "int",
        "i64", "f64", "bool", "text", "bytes", "record", "union", "match", "capability" };
    if (tok.empty() || !isLower(tok.front()) || reserved.contains(tok)) {
        return false;
    }
    for (std::size_t i = 1; i < tok.size(); ++i) {
        const char ch = tok[i];
        if ((ch != '_') && !isLower(ch) && !isDigit(ch)) {
            return false;
        }
    }
    return true;
}

/// @brief Return true when a token satisfies UpperCamelCase type name rules.
/// @satisfies VICTORIOS-WSBC-001
/// @param tok Tok.
/// @return True when a token satisfies uppercamelcase type name rules.
inline bool isTypeName(const std::string& tok)
{
    if (tok.empty() || !isUpper(tok.front())) {
        return false;
    }
    for (std::size_t i = 1; i < tok.size(); ++i) {
        const char ch = tok[i];
        if (!isUpper(ch) && !isLower(ch) && !isDigit(ch)) {
            return false;
        }
    }
    return true;
}

/// @brief Return true when a type name is reserved for built-in types or intrinsics.
/// @satisfies VICTORIOS-WSBC-001
/// @param tok Tok.
/// @return True when a type name is reserved for built-in types or intrinsics.
inline bool isReservedTypeName(const std::string& tok)
{
    static const StringSet reserved = { "Option", "Result", "Int", "I64", "F64", "List", "Text", "Bytes", "Map" };
    return reserved.contains(tok);
}

/// Read canonical tokens from a serialised type name.
/// @satisfies VICTORIOS-WSBC-002
struct TypeCursor final {
    /// Encoded type name.
    /// @satisfies VICTORIOS-WSBC-002
    std::string source;
    /// Current token.
    /// @satisfies VICTORIOS-WSBC-002
    std::string token;
    /// Next unread byte.
    /// @satisfies VICTORIOS-WSBC-002
    std::size_t offset {};
    /// First byte of the current token.
    /// @satisfies VICTORIOS-WSBC-002
    std::size_t start {};
    /// @brief Read one identifier or delimiter.
    /// @satisfies VICTORIOS-WSBC-002
    void advance()
    {
        if ((offset < source.size()) && (source[offset] == ' ')) {
            ++offset;
        }
        start = offset;
        if (offset < source.size()) {
            ++offset;
            if (isWordByte(source[start])) {
                while ((offset < source.size()) && isWordByte(source[offset])) {
                    ++offset;
                }
            }
        }
        token = source.substr(start, offset - start);
    }
    /// @brief Consume an optional delimiter.
    /// @satisfies VICTORIOS-WSBC-002
    /// @param expected Expected.
    /// @return Consume an optional delimiter.
    bool take(const std::string& expected)
    {
        if (token != expected) {
            return false;
        }
        advance();
        return true;
    }
    /// @brief Reject an invalid name.
    /// @satisfies VICTORIOS-WSBC-002
    /// @param reason Reason.
    [[noreturn]] void fail(const std::string& reason) const
    {
        throw std::runtime_error(reason);
    }
    /// @brief Require a matching delimiter.
    /// @satisfies VICTORIOS-WSBC-002
    /// @param expected Expected.
    void need(const std::string& expected)
    {
        if (!take(expected)) {
            fail("invalid type delimiter");
        }
    }
};

} // namespace wsbc
