// REQ-001, REQ-004, REQ-007, REQ-010, REQ-011 / JSON-001.
#include "json/Parser.hpp"

#include <charconv>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <limits>
#include <optional>
#include <string>
#include <system_error>
#include <utility>

namespace json {

namespace {

/// @brief Encodes a Unicode scalar value as UTF-8 bytes and appends it to `out` (`RFC 8259 §7`).
/// @details Handles 1-byte ASCII through 4-byte supplementary plane code points (U+10000..U+10FFFF).
/// @param[in] codePoint Unicode scalar value in `[0, 0x10FFFF]`.
/// @param[in,out] out Destination UTF-8 string buffer.
/// @throws std::bad_alloc when appending exceeds capacity.
/// @satisfies JSON-001-02
void appendUtf8(std::uint32_t codePoint, std::string& out)
{
    if (codePoint <= 0x7FU) {
        out.push_back(static_cast<char>(codePoint));
    } else if (codePoint <= 0x7FFU) {
        out.push_back(static_cast<char>(0xC0U | (codePoint >> 6U)));
        out.push_back(static_cast<char>(0x80U | (codePoint & 0x3FU)));
    } else if (codePoint <= 0xFFFFU) {
        out.push_back(static_cast<char>(0xE0U | (codePoint >> 12U)));
        out.push_back(static_cast<char>(0x80U | ((codePoint >> 6U) & 0x3FU)));
        out.push_back(static_cast<char>(0x80U | (codePoint & 0x3FU)));
    } else {
        out.push_back(static_cast<char>(0xF0U | (codePoint >> 18U)));
        out.push_back(static_cast<char>(0x80U | ((codePoint >> 12U) & 0x3FU)));
        out.push_back(static_cast<char>(0x80U | ((codePoint >> 6U) & 0x3FU)));
        out.push_back(static_cast<char>(0x80U | (codePoint & 0x3FU)));
    }
}

/// @brief Recursive-descent RFC 8259 JSON parser state (`JSON-001`, `DepthBoundedInv`).
/// @details Tracks input slice, current byte offset, and nesting depth bound without exceptions.
/// @satisfies JSON-001-02
class Parser {
public:
    /// @brief Constructs a parser over `input` bounded by `maxDepth`.
    /// @details Does not copy `input`; caller must keep the backing buffer alive during parsing.
    /// @param[in] input UTF-8 JSON source view.
    /// @param[in] maxDepth Maximum permitted array/object nesting depth.
    /// @throws None (noexcept).
    Parser(std::string_view input, std::size_t maxDepth) noexcept
        : m_input(input)
        , m_maxDepth(maxDepth)
    {
    }

    /// @brief Parses a complete JSON document and rejects trailing non-whitespace tokens.
    /// @details Enforces `JSON-001` (`~trailing_tokens`) per `RFC 8259 §2`.
    /// @return Parsed `Value` or `ParseError`.
    /// @throws std::bad_alloc when constructing strings or containers fails.
    [[nodiscard]] std::expected<Value, ParseError> parseDocument()
    {
        skipWhitespace();
        if (m_pos >= m_input.size())
            return fail(ParseErrorCode::UnexpectedEndOfInput);

        std::expected<Value, ParseError> value = parseValue(0);
        if (!value)
            return std::unexpected(value.error());

        skipWhitespace();
        if (m_pos != m_input.size())
            return fail(ParseErrorCode::TrailingContent);

        return value;
    }

private:
    /// @brief Constructs an unexpected `ParseError` at the current offset.
    /// @details Uses `m_pos` as the reported byte offset.
    /// @param[in] code Error category.
    /// @return Unexpected `ParseError`.
    /// @throws None (noexcept).
    [[nodiscard]] std::unexpected<ParseError> fail(ParseErrorCode code) const noexcept
    {
        return std::unexpected(ParseError { .code = code, .offset = m_pos });
    }

    /// @brief Consumes RFC 8259 §2 insignificant whitespace (`0x20`, `0x09`, `0x0A`, `0x0D`).
    /// @details Intentionally excludes non-RFC whitespace such as vertical tab or NBSP.
    /// @throws None (noexcept).
    void skipWhitespace() noexcept
    {
        while (m_pos < m_input.size()) {
            const char ch = m_input[m_pos];
            if ((ch == ' ') || (ch == '\t') || (ch == '\n') || (ch == '\r'))
                ++m_pos;
            else
                break;
        }
    }

    /// @brief Parses a single JSON value at recursion `depth`.
    /// @details Dispatches strictly on the first RFC 8259 grammar character.
    /// @param[in] depth Current container nesting depth.
    /// @return Parsed `Value` or `ParseError`.
    /// @throws std::bad_alloc when allocation fails.
    [[nodiscard]] std::expected<Value, ParseError> parseValue(std::size_t depth)
    {
        skipWhitespace();
        if (m_pos >= m_input.size())
            return fail(ParseErrorCode::UnexpectedEndOfInput);

        const char ch = m_input[m_pos];
        switch (ch) {
        case 'n':
            return parseLiteral("null", Value(nullptr));
        case 't':
            return parseLiteral("true", Value(true));
        case 'f':
            return parseLiteral("false", Value(false));
        case '"': {
            std::expected<std::string, ParseError> str = parseString();
            if (!str)
                return std::unexpected(str.error());
            return Value(std::move(*str));
        }
        case '[':
            return parseArray(depth);
        case '{':
            return parseObject(depth);
        default:
            if ((ch == '-') || ((ch >= '0') && (ch <= '9')))
                return parseNumber();
            return fail(ParseErrorCode::UnexpectedCharacter);
        }
    }

    /// @brief Matches an exact JSON literal (`null`, `true`, or `false`).
    /// @details Rejects truncated or mismatched characters (`RFC 8259 §3`).
    /// @param[in] expected Expected literal token.
    /// @param[in] value Resulting JSON value on match.
    /// @return `value` on match, or `ParseErrorCode::InvalidLiteral`.
    /// @throws None (noexcept).
    [[nodiscard]] std::expected<Value, ParseError> parseLiteral(std::string_view expected, Value value) noexcept
    {
        if (m_input.substr(m_pos, expected.size()) != expected)
            return fail(ParseErrorCode::InvalidLiteral);
        m_pos += expected.size();
        return value;
    }

    /// @brief Parses a 4-digit hexadecimal escape sequence (`\uXXXX`).
    /// @details Assumes the caller has already consumed `\u`.
    /// @return 16-bit code unit on success, or `ParseErrorCode::InvalidStringEscape`.
    /// @throws None (noexcept).
    [[nodiscard]] std::expected<std::uint16_t, ParseError> parseHex4() noexcept
    {
        if (m_pos + 4 > m_input.size())
            return fail(ParseErrorCode::InvalidStringEscape);

        std::uint16_t value = 0;
        for (int i = 0; i < 4; ++i) {
            const char ch       = m_input[m_pos + static_cast<std::size_t>(i)];
            std::uint16_t digit = 0;
            if ((ch >= '0') && (ch <= '9'))
                digit = static_cast<std::uint16_t>(ch - '0');
            else if ((ch >= 'a') && (ch <= 'f'))
                digit = static_cast<std::uint16_t>(10 + ch - 'a');
            else if ((ch >= 'A') && (ch <= 'F'))
                digit = static_cast<std::uint16_t>(10 + ch - 'A');
            else
                return fail(ParseErrorCode::InvalidStringEscape);
            value = static_cast<std::uint16_t>(
                (static_cast<unsigned int>(value) << 4U) | static_cast<unsigned int>(digit));
        }
        m_pos += 4;
        return value;
    }

    /// @brief Decodes one `\uXXXX` escape sequence (including surrogate pairs) into `result`.
    /// @param[in,out] result Output UTF-8 buffer.
    /// @return Empty expected on success, or `ParseError`.
    /// @throws std::bad_alloc when string growth fails.
    [[nodiscard]] std::expected<void, ParseError> parseUnicodeEscape(std::string& result)
    {
        const std::expected<std::uint16_t, ParseError> first = parseHex4();
        if (!first)
            return std::unexpected(first.error());
        if ((*first >= 0xDC00U) && (*first <= 0xDFFFU))
            return std::unexpected(fail(ParseErrorCode::InvalidUtf16Surrogate).error());
        if ((*first < 0xD800U) || (*first > 0xDBFFU)) {
            appendUtf8(*first, result);
            return {};
        }
        if ((m_pos + 2 > m_input.size()) || (m_input[m_pos] != '\\') || (m_input[m_pos + 1] != 'u'))
            return std::unexpected(fail(ParseErrorCode::InvalidUtf16Surrogate).error());
        m_pos += 2;
        const std::expected<std::uint16_t, ParseError> second = parseHex4();
        if (!second)
            return std::unexpected(second.error());
        if ((*second < 0xDC00U) || (*second > 0xDFFFU))
            return std::unexpected(fail(ParseErrorCode::InvalidUtf16Surrogate).error());
        const std::uint32_t codePoint = 0x10000U
            + ((static_cast<std::uint32_t>(*first - 0xD800U) << 10U) | static_cast<std::uint32_t>(*second - 0xDC00U));
        appendUtf8(codePoint, result);
        return {};
    }

    /// @brief Decodes one backslash escape sequence inside a JSON string.
    /// @param[in,out] result Output UTF-8 buffer.
    /// @return Empty expected on success, or `ParseError`.
    /// @throws std::bad_alloc when string growth fails.
    [[nodiscard]] std::expected<void, ParseError> parseEscape(std::string& result)
    {
        if (m_pos >= m_input.size())
            return std::unexpected(fail(ParseErrorCode::UnexpectedEndOfInput).error());
        const char esc = m_input[m_pos++];
        if (esc == 'u')
            return parseUnicodeEscape(result);
        static constexpr std::string_view kKeys { "\"\\/bfnrt" };
        static constexpr std::string_view kVals { "\"\\/\b\f\n\r\t" };
        const std::size_t idx = kKeys.find(esc);
        if (idx == std::string_view::npos)
            return std::unexpected(fail(ParseErrorCode::InvalidStringEscape).error());
        result.push_back(kVals[idx]);
        return {};
    }

    /// @brief Maps a multi-byte UTF-8 lead byte to packed `(len << 16) | (minB1 << 8) | maxB1` bounds.
    /// @param[in] b0 Lead byte (`>= 0x80`).
    /// @return Packed `RFC 3629` sequence bounds, or `0` for invalid lead bytes.
    /// @throws None (noexcept).
    [[nodiscard]] static std::uint32_t utf8LeadBounds(unsigned char b0) noexcept
    {
        if ((b0 >= 0xC2U) && (b0 <= 0xDFU))
            return 0x0280BFU;
        if (b0 == 0xE0U)
            return 0x03A0BFU;
        if (b0 == 0xEDU)
            return 0x03809FU;
        if ((b0 >= 0xE1U) && (b0 <= 0xEFU))
            return 0x0380BFU;
        if (b0 == 0xF0U)
            return 0x0490BFU;
        if (b0 == 0xF4U)
            return 0x04808FU;
        if ((b0 >= 0xF1U) && (b0 <= 0xF3U))
            return 0x0480BFU;
        return 0U;
    }

    /// @brief Validates a multi-byte `RFC 3629` UTF-8 scalar starting at `offset` in `input`.
    /// @param[in] input Source byte slice.
    /// @param[in] offset Starting byte offset.
    /// @return Valid byte length in `[2, 4]`, or `std::nullopt` for overlong, surrogate, truncated, or invalid bytes.
    /// @throws None (noexcept).
    [[nodiscard]] static std::optional<std::size_t> validateRawUtf8At(
        std::string_view input, std::size_t offset) noexcept
    {
        if (offset >= input.size())
            return std::nullopt;
        const std::uint32_t rule = utf8LeadBounds(static_cast<unsigned char>(input[offset]));
        const std::size_t len    = rule >> 16U;
        if ((len == 0U) || (len > (input.size() - offset)))
            return std::nullopt;
        const auto minB1 = static_cast<unsigned char>((rule >> 8U) & 0xFFU);
        const auto maxB1 = static_cast<unsigned char>(rule & 0xFFU);
        const auto b1    = static_cast<unsigned char>(input[offset + 1U]);
        if ((b1 < minB1) || (b1 > maxB1))
            return std::nullopt;
        for (std::size_t k = 2U; k < len; ++k) {
            const auto bk = static_cast<unsigned char>(input[offset + k]);
            if ((bk & 0xC0U) != 0x80U)
                return std::nullopt;
        }
        return len;
    }

    /// @brief Parses an RFC 8259 §7 JSON string including escapes and UTF-16 surrogates.
    /// @details Rejects unescaped control bytes `< 0x20` and unpaired surrogates.
    /// @return Decoded UTF-8 string, or `ParseError`.
    /// @throws std::bad_alloc when string growth fails.
    [[nodiscard]] std::expected<std::string, ParseError> parseString()
    {
        ++m_pos; // Skip opening quote.
        std::string result;
        while (m_pos < m_input.size()) {
            const unsigned char ch = static_cast<unsigned char>(m_input[m_pos]);
            if (ch == '"') {
                ++m_pos;
                return result;
            }
            if (ch < 0x20U)
                return fail(ParseErrorCode::UnescapedControlCharacter);
            if (ch != '\\') {
                if (ch < 0x80U) {
                    result.push_back(static_cast<char>(ch));
                    ++m_pos;
                    continue;
                }
                const std::optional<std::size_t> seqLen = validateRawUtf8At(m_input, m_pos);
                if (!seqLen.has_value())
                    return fail(ParseErrorCode::UnexpectedCharacter);
                result.append(m_input.substr(m_pos, *seqLen));
                m_pos += *seqLen;
                continue;
            }
            ++m_pos; // Skip backslash.
            const std::expected<void, ParseError> escOk = parseEscape(result);
            if (!escOk)
                return std::unexpected(escOk.error());
        }
        return fail(ParseErrorCode::UnexpectedEndOfInput);
    }

    /// @brief Reports whether `ch` is an ASCII decimal digit.
    /// @param[in] ch Input character.
    /// @return `true` for `'0'..'9'`.
    /// @throws None (noexcept).
    static bool isDigit(char ch) noexcept
    {
        return (ch >= '0') && (ch <= '9');
    }

    /// @brief Consumes zero or more ASCII decimal digits at `m_pos`.
    /// @throws None (noexcept).
    void skipDigits() noexcept
    {
        while ((m_pos < m_input.size()) && isDigit(m_input[m_pos]))
            ++m_pos;
    }

    /// @brief Scans the optional sign and integer part of an `RFC 8259 §6` number.
    /// @return `true` when syntactically valid.
    /// @throws None (noexcept).
    [[nodiscard]] bool scanIntPart() noexcept
    {
        if ((m_pos < m_input.size()) && (m_input[m_pos] == '-'))
            ++m_pos;
        if (m_pos >= m_input.size())
            return false;
        if (m_input[m_pos] == '0') {
            ++m_pos;
            return (m_pos >= m_input.size()) || !isDigit(m_input[m_pos]);
        }
        if (!isDigit(m_input[m_pos]))
            return false;
        skipDigits();
        return true;
    }

    /// @brief Scans an optional fractional part, updating `isFloat`.
    /// @param[in,out] isFloat Set to `true` when `.` is encountered.
    /// @return `true` when syntactically valid.
    /// @throws None (noexcept).
    [[nodiscard]] bool scanFraction(bool& isFloat) noexcept
    {
        if ((m_pos >= m_input.size()) || (m_input[m_pos] != '.'))
            return true;
        isFloat = true;
        ++m_pos;
        if ((m_pos >= m_input.size()) || !isDigit(m_input[m_pos]))
            return false;
        skipDigits();
        return true;
    }

    /// @brief Scans an optional exponent part, updating `isFloat`.
    /// @param[in,out] isFloat Set to `true` when `e` or `E` is encountered.
    /// @return `true` when syntactically valid.
    /// @throws None (noexcept).
    [[nodiscard]] bool scanExponent(bool& isFloat) noexcept
    {
        if ((m_pos >= m_input.size()) || ((m_input[m_pos] != 'e') && (m_input[m_pos] != 'E')))
            return true;
        isFloat = true;
        ++m_pos;
        if ((m_pos < m_input.size()) && ((m_input[m_pos] == '+') || (m_input[m_pos] == '-')))
            ++m_pos;
        if ((m_pos >= m_input.size()) || !isDigit(m_input[m_pos]))
            return false;
        skipDigits();
        return true;
    }

    /// @brief Scans an optional fractional or exponent part, updating `isFloat`.
    /// @param[in,out] isFloat Set to `true` when `.` or `e`/`E` is encountered.
    /// @return `true` when syntactically valid.
    /// @throws None (noexcept).
    [[nodiscard]] bool scanFracAndExp(bool& isFloat) noexcept
    {
        return scanFraction(isFloat) && scanExponent(isFloat);
    }

    /// @brief Parses a strict RFC 8259 §6 number token into `Integer` or `Number`.
    /// @details Rejects leading zeros, leading `+`, trailing dots, and empty exponents.
    /// @return Numeric `Value` or `ParseErrorCode::InvalidNumber`.
    /// @throws None (noexcept).
    [[nodiscard]] std::expected<Value, ParseError> parseNumber() noexcept
    {
        const std::size_t start = m_pos;
        bool isFloat            = false;
        if (!scanIntPart() || !scanFracAndExp(isFloat))
            return fail(ParseErrorCode::InvalidNumber);
        const char* begin = m_input.data() + start;
        const char* end   = m_input.data() + m_pos;
        if (!isFloat) {
            std::int64_t intVal  = 0;
            const auto [ptr, ec] = std::from_chars(begin, end, intVal);
            if ((ec == std::errc {}) && (ptr == end))
                return Value(intVal);
        }
#if defined(_LIBCPP_VERSION)
        const std::size_t len = static_cast<std::size_t>(end - begin);
        if (len >= 128U)
            return fail(ParseErrorCode::InvalidNumber);
        char numBuf[128] {};
        std::memcpy(numBuf, begin, len);
        char* ptr           = nullptr;
        const double dblVal = std::strtod(numBuf, &ptr);
        if ((ptr != (numBuf + len)) || !std::isfinite(dblVal))
            return fail(ParseErrorCode::InvalidNumber);
        return Value(dblVal);
#else
        double dblVal        = 0.0;
        const auto [ptr, ec] = std::from_chars(begin, end, dblVal);
        if ((ec != std::errc {}) || (ptr != end) || !std::isfinite(dblVal))
            return fail(ParseErrorCode::InvalidNumber);
        return Value(dblVal);
#endif
    }

    /// @brief Parses a JSON array (`RFC 8259 §5`) enforcing `m_maxDepth`.
    /// @details Rejects trailing commas and unclosed brackets.
    /// @param[in] depth Current container nesting depth.
    /// @return Parsed `Value` holding `Value::Array`, or `ParseError`.
    /// @throws std::bad_alloc when vector growth fails.
    [[nodiscard]] std::expected<Value, ParseError> parseArray(std::size_t depth)
    {
        if (depth >= m_maxDepth)
            return fail(ParseErrorCode::MaxDepthExceeded);

        ++m_pos; // Skip '['.
        Value::Array items;
        skipWhitespace();
        if (m_pos >= m_input.size())
            return fail(ParseErrorCode::UnexpectedEndOfInput);
        if (m_input[m_pos] == ']') {
            ++m_pos;
            return Value(std::move(items));
        }

        while (true) {
            std::expected<Value, ParseError> elem = parseValue(depth + 1);
            if (!elem)
                return std::unexpected(elem.error());
            items.push_back(std::move(*elem));

            skipWhitespace();
            if (m_pos >= m_input.size())
                return fail(ParseErrorCode::UnexpectedEndOfInput);
            if (m_input[m_pos] == ']') {
                ++m_pos;
                return Value(std::move(items));
            }
            if (m_input[m_pos] != ',')
                return fail(ParseErrorCode::UnexpectedCharacter);
            ++m_pos; // Skip ','.
        }
    }

    /// @brief Inserts or replaces an object member using last-wins semantics.
    /// @param[in,out] members Target object member list.
    /// @param[in] key Member key string.
    /// @param[in] val Member value.
    /// @throws std::bad_alloc when vector growth fails.
    static void upsertObjectMember(Value::Object& members, std::string key, Value val)
    {
        for (auto& [existingKey, existingVal] : members) {
            if (existingKey == key) {
                existingVal = std::move(val);
                return;
            }
        }
        members.emplace_back(std::move(key), std::move(val));
    }

    /// @brief Parses one `"key" : value` pair and inserts it into `members`.
    /// @param[in] depth Current container nesting depth.
    /// @param[in,out] members Target object member list.
    /// @return Empty expected on success, or `ParseError`.
    /// @throws std::bad_alloc when vector/string growth fails.
    [[nodiscard]] std::expected<void, ParseError> parseObjectMember(std::size_t depth, Value::Object& members)
    {
        skipWhitespace();
        if (m_pos >= m_input.size())
            return std::unexpected(fail(ParseErrorCode::UnexpectedEndOfInput).error());
        if (m_input[m_pos] != '"')
            return std::unexpected(fail(ParseErrorCode::UnexpectedCharacter).error());
        std::expected<std::string, ParseError> key = parseString();
        if (!key)
            return std::unexpected(key.error());
        skipWhitespace();
        if (m_pos >= m_input.size())
            return std::unexpected(fail(ParseErrorCode::UnexpectedEndOfInput).error());
        if (m_input[m_pos] != ':')
            return std::unexpected(fail(ParseErrorCode::UnexpectedCharacter).error());
        ++m_pos; // Skip ':'.
        std::expected<Value, ParseError> val = parseValue(depth + 1);
        if (!val)
            return std::unexpected(val.error());
        upsertObjectMember(members, std::move(*key), std::move(*val));
        return {};
    }

    /// @brief Parses a JSON object (`RFC 8259 §4`) enforcing `m_maxDepth`.
    /// @details Duplicate keys are resolved with last-wins semantics via `Value::find`.
    /// @param[in] depth Current container nesting depth.
    /// @return Parsed `Value` holding `Value::Object`, or `ParseError`.
    /// @throws std::bad_alloc when vector/string growth fails.
    [[nodiscard]] std::expected<Value, ParseError> parseObject(std::size_t depth)
    {
        if (depth >= m_maxDepth)
            return fail(ParseErrorCode::MaxDepthExceeded);
        ++m_pos; // Skip '{'.
        Value::Object members;
        skipWhitespace();
        if (m_pos >= m_input.size())
            return fail(ParseErrorCode::UnexpectedEndOfInput);
        if (m_input[m_pos] == '}') {
            ++m_pos;
            return Value(std::move(members));
        }
        while (true) {
            const std::expected<void, ParseError> ok = parseObjectMember(depth, members);
            if (!ok)
                return std::unexpected(ok.error());
            skipWhitespace();
            if (m_pos >= m_input.size())
                return fail(ParseErrorCode::UnexpectedEndOfInput);
            if (m_input[m_pos] == '}') {
                ++m_pos;
                return Value(std::move(members));
            }
            if (m_input[m_pos] != ',')
                return fail(ParseErrorCode::UnexpectedCharacter);
            ++m_pos; // Skip ','.
        }
    }

    std::string_view m_input; ///< Source JSON text view.
    std::size_t m_pos { 0 }; ///< Current byte offset within `m_input`.
    std::size_t m_maxDepth; ///< Maximum permitted nesting depth (`DepthBoundedInv`).
};

} // namespace

/// @satisfies JSON-001-02
std::expected<Value, ParseError> parse(std::string_view input, std::size_t maxDepth)
{
    Parser parser(input, maxDepth);
    return parser.parseDocument();
}

/// @satisfies JSON-001-02
std::string_view describeParseError(ParseErrorCode code) noexcept
{
    switch (code) {
    case ParseErrorCode::UnexpectedEndOfInput:
        return "Unexpected end of JSON input";
    case ParseErrorCode::UnexpectedCharacter:
        return "Unexpected character in JSON input";
    case ParseErrorCode::InvalidLiteral:
        return "Invalid JSON literal";
    case ParseErrorCode::InvalidNumber:
        return "Invalid JSON number";
    case ParseErrorCode::InvalidStringEscape:
        return "Invalid escape sequence in JSON string";
    case ParseErrorCode::UnescapedControlCharacter:
        return "Unescaped control character in JSON string";
    case ParseErrorCode::InvalidUtf16Surrogate:
        return "Invalid UTF-16 surrogate pair in JSON string";
    case ParseErrorCode::TrailingContent:
        return "Trailing content after root JSON value";
    case ParseErrorCode::MaxDepthExceeded:
        return "JSON nesting depth exceeded maximum limit";
    // misra-cpp23-exempt: MISRA-M23-026 (std-byteswap-unreachable) - case terminates explicitly
    default:
        std::unreachable();
    }
}

} // namespace json
