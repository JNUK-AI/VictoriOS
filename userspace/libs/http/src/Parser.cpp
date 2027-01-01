// REQ-001, REQ-004, REQ-007, REQ-010, REQ-011 / HTTP-001, HTTP-002.
#include "http/Parser.hpp"

#include <charconv>
#include <limits>
#include <optional>
#include <system_error>
#include <utility>

namespace http {

namespace {

/// @brief Trims leading and trailing optional whitespace (`SP` / `HTAB`, `RFC 9110 §5.6.3`).
/// @details Preserves internal whitespace inside header field values.
/// @param[in] value Raw header field value slice.
/// @return Trimmed view.
/// @throws None (noexcept).
/// @satisfies HTTP-001-02
[[nodiscard]] std::string_view trimOws(std::string_view value) noexcept
{
    while (!value.empty() && ((value.front() == ' ') || (value.front() == '\t')))
        value.remove_prefix(1);
    while (!value.empty() && ((value.back() == ' ') || (value.back() == '\t')))
        value.remove_suffix(1);
    return value;
}

/// @brief Validates whether `ch` is an RFC 9110 §5.6.2 HTTP `tchar` token character.
/// @details Used for request method tokens and header field names.
/// @param[in] ch Input byte.
/// @return `true` when `ch` is a valid `tchar`, otherwise `false`.
/// @throws None (noexcept).
/// @satisfies HTTP-001-02
[[nodiscard]] bool isTokenChar(unsigned char ch) noexcept
{
    static constexpr std::string_view kTokenPunct { "!#$%&'*+-.^_`|~" };
    return ((ch >= '0') && (ch <= '9')) || ((ch >= 'a') && (ch <= 'z')) || ((ch >= 'A') && (ch <= 'Z'))
        || (kTokenPunct.find(static_cast<char>(ch)) != std::string_view::npos);
}

/// @brief Checks whether a string is a non-empty RFC 9110 §5.6.2 `token`.
/// @details Rejects empty strings and any byte failing `isTokenChar`.
/// @param[in] value Candidate token view.
/// @return `true` when valid token, otherwise `false`.
/// @throws None (noexcept).
/// @satisfies HTTP-001-02
[[nodiscard]] bool isValidToken(std::string_view value) noexcept
{
    if (value.empty())
        return false;
    for (const char ch : value) {
        if (!isTokenChar(static_cast<unsigned char>(ch)))
            return false;
    }
    return true;
}

/// @brief Returns `true` when `ch` is a valid `RFC 6750 §2.1` `b64token` body character.
/// @param[in] ch Input byte.
/// @return `true` for ASCII alphanumerics or `-._~+/`.
/// @throws None (noexcept).
/// @satisfies HTTP-001-02
[[nodiscard]] bool isB64BodyChar(unsigned char ch) noexcept
{
    static constexpr std::string_view kB64Punct { "-._~+/" };
    return ((ch >= '0') && (ch <= '9')) || ((ch >= 'a') && (ch <= 'z')) || ((ch >= 'A') && (ch <= 'Z'))
        || (kB64Punct.find(static_cast<char>(ch)) != std::string_view::npos);
}

/// @brief Checks whether a Bearer token conforms to `RFC 6750 §2.1` `b64token` syntax.
/// @details Allows `[A-Za-z0-9\-._~+/]+` followed by zero or more trailing `=` padding characters.
/// @param[in] token Candidate Bearer token.
/// @return `true` when valid `b64token`, otherwise `false`.
/// @throws None (noexcept).
/// @satisfies HTTP-001-02
[[nodiscard]] bool isValidB64Token(std::string_view token) noexcept
{
    if (token.empty())
        return false;
    bool seenPadding  = false;
    bool seenBodyChar = false;
    for (const char rawCh : token) {
        const unsigned char ch = static_cast<unsigned char>(rawCh);
        if (ch == '=') {
            if (!seenBodyChar)
                return false;
            seenPadding = true;
            continue;
        }
        if (seenPadding || !isB64BodyChar(ch))
            return false;
        seenBodyChar = true;
    }
    return seenBodyChar;
}

/// @brief Parses a non-negative decimal `Content-Length` value (`RFC 9112 §6.3`).
/// @details Rejects leading signs, whitespace, non-digits, and `std::size_t` overflow.
/// @param[in] value Trimmed `Content-Length` header value.
/// @return Parsed byte count, or `std::nullopt` when invalid.
/// @throws None (noexcept).
/// @satisfies HTTP-001-02
[[nodiscard]] std::optional<std::size_t> parseContentLength(std::string_view value) noexcept
{
    if (value.empty())
        return std::nullopt;
    for (const char ch : value) {
        if ((ch < '0') || (ch > '9'))
            return std::nullopt;
    }
    std::size_t length   = 0;
    const auto [ptr, ec] = std::from_chars(value.data(), value.data() + value.size(), length);
    if ((ec != std::errc {}) || (ptr != value.data() + value.size()))
        return std::nullopt;
    return length;
}

/// @brief Maximum permitted length of a single chunk-size line (`RFC 9112 §7.1.1`).
constexpr std::size_t maxChunkSizeLineBytes { 64 };

/// @brief Maximum permitted aggregate length of optional chunked trailers (`RFC 9112 §7.1.2`).
constexpr std::size_t maxTrailerBytes { 4096 };

/// @brief Result of scanning/decoding a `Transfer-Encoding: chunked` body (`RFC 9112 §7.1`).
/// @satisfies HTTP-001-02
struct ChunkScanResult {
    FramingStatus status { FramingStatus::NeedMoreBody }; ///< Scan status (`NeedMoreBody`, `Complete`, or `Invalid`).
    std::size_t consumedBytes { 0 }; ///< Total wire bytes consumed when `Complete`.
    std::optional<ParseErrorCode> error { std::nullopt }; ///< Populated iff `status == Invalid`.
};

/// @brief Decodes one ASCII hexadecimal digit byte.
/// @param[in] ch Input byte.
/// @return Digit value in `[0, 15]`, or `std::nullopt`.
/// @throws None (noexcept).
/// @satisfies HTTP-001-02
[[nodiscard]] std::optional<std::size_t> hexDigitValue(unsigned char ch) noexcept
{
    if ((ch >= '0') && (ch <= '9'))
        return static_cast<std::size_t>(ch - '0');
    if ((ch >= 'a') && (ch <= 'f'))
        return static_cast<std::size_t>(10 + (ch - 'a'));
    if ((ch >= 'A') && (ch <= 'F'))
        return static_cast<std::size_t>(10 + (ch - 'A'));
    return std::nullopt;
}

/// @brief Returns `true` when `line` contains no `NUL` or disallowed ASCII control characters.
/// @param[in] line Wire bytes to inspect.
/// @return `true` when safe (allows horizontal tab `0x09` and printable or obs-text bytes only).
/// @throws None (noexcept).
/// @satisfies HTTP-002-02
[[nodiscard]] bool hasNoDisallowedCtl(std::string_view line) noexcept
{
    for (const char ch : line) {
        const auto b = static_cast<unsigned char>(ch);
        if (((b < 0x20U) && (b != '\t')) || (b == 0x7FU))
            return false;
    }
    return true;
}

/// @brief Returns `true` when every byte of `target` is RFC 9110 `VCHAR` (`0x21..0x7E`).
/// @param[in] target Request target token.
/// @return `true` when non-empty and strictly `VCHAR`.
/// @throws None (noexcept).
/// @satisfies HTTP-002-02
[[nodiscard]] bool isValidRequestTarget(std::string_view target) noexcept
{
    if (target.empty())
        return false;
    for (const char ch : target) {
        const auto b = static_cast<unsigned char>(ch);
        if ((b < 0x21U) || (b > 0x7EU))
            return false;
    }
    return true;
}

/// @brief Extracts the hexadecimal chunk-size prefix before any `;` extension and trims trailing whitespace.
/// @param[in] line Raw chunk-size header line excluding `CRLF`.
/// @return Trimmed hexadecimal prefix view.
/// @throws None (noexcept).
/// @satisfies HTTP-005-02
[[nodiscard]] std::string_view trimChunkHexPrefix(std::string_view line) noexcept
{
    const std::size_t semi   = line.find(';');
    std::string_view hexPart = (semi == std::string_view::npos) ? line : line.substr(0, semi);
    while (!hexPart.empty() && ((hexPart.back() == ' ') || (hexPart.back() == '\t')))
        hexPart.remove_suffix(1U);
    return hexPart;
}

/// @brief Parses one strict hexadecimal chunk-size header line with overflow checks.
/// @param[in] line Raw chunk-size line excluding `CRLF`.
/// @return Parsed chunk payload size in bytes, or `std::nullopt` when invalid.
/// @throws None (noexcept).
/// @satisfies HTTP-001-02
[[nodiscard]] std::optional<std::size_t> parseChunkSizeLine(std::string_view line) noexcept
{
    if (line.empty() || (line.size() > maxChunkSizeLineBytes) || !hasNoDisallowedCtl(line)
        || (line.find_first_of("\r\n") != std::string_view::npos))
        return std::nullopt;
    const std::string_view hexPart = trimChunkHexPrefix(line);
    if (hexPart.empty() || !hexDigitValue(static_cast<unsigned char>(hexPart.front())).has_value())
        return std::nullopt;
    std::size_t value = 0;
    for (const char raw : hexPart) {
        const std::optional<std::size_t> digit = hexDigitValue(static_cast<unsigned char>(raw));
        if (!digit || (value > (std::numeric_limits<std::size_t>::max() - *digit) / 16))
            return std::nullopt;
        value = value * 16 + *digit;
    }
    return value;
}

/// @brief Scans one chunk-size header and payload block inside a chunked HTTP body.
/// @param[in] bodyView Raw wire bytes starting after `\r\n\r\n`.
/// @param[in,out] pos Current byte cursor advanced past the chunk on success.
/// @param[in,out] decodedBytes Cumulative decoded payload size.
/// @param[in] maxBody Maximum permitted decoded body bytes.
/// @param[out] decodedOut Optional destination receiving decoded chunk bytes.
/// @return `std::nullopt` to continue scanning, or terminal `ChunkScanResult` (zero chunk ends with `Complete`).
/// @throws std::bad_alloc when appending to `decodedOut` fails.
/// @satisfies HTTP-001-02
[[nodiscard]] std::optional<ChunkScanResult> scanChunkBlock(std::string_view bodyView, std::size_t& pos,
    std::size_t& decodedBytes, std::size_t maxBody, std::string* decodedOut)
{
    const std::size_t lineEnd = bodyView.find("\r\n", pos);
    if (lineEnd == std::string_view::npos) {
        return (bodyView.size() - pos > maxChunkSizeLineBytes)
            ? ChunkScanResult { FramingStatus::Invalid, 0, ParseErrorCode::MalformedChunkedBody }
            : ChunkScanResult { FramingStatus::NeedMoreBody, 0, std::nullopt };
    }
    const std::optional<std::size_t> chunkSize = parseChunkSizeLine(bodyView.substr(pos, lineEnd - pos));
    if (!chunkSize)
        return ChunkScanResult { FramingStatus::Invalid, 0, ParseErrorCode::MalformedChunkedBody };
    pos = lineEnd + 2;
    if (*chunkSize == 0)
        return ChunkScanResult { FramingStatus::Complete, pos, std::nullopt };
    if ((*chunkSize > maxBody) || (decodedBytes > maxBody - *chunkSize))
        return ChunkScanResult { FramingStatus::Invalid, 0, ParseErrorCode::BodyTooLarge };
    if (bodyView.size() - pos < *chunkSize + 2)
        return ChunkScanResult { FramingStatus::NeedMoreBody, 0, std::nullopt };
    if ((bodyView[pos + *chunkSize] != '\r') || (bodyView[pos + *chunkSize + 1] != '\n'))
        return ChunkScanResult { FramingStatus::Invalid, 0, ParseErrorCode::MalformedChunkedBody };
    if ((decodedOut != nullptr))
        decodedOut->append(bodyView.data() + pos, *chunkSize);
    decodedBytes = decodedBytes + *chunkSize;
    pos += *chunkSize + 2;
    return std::nullopt;
}

/// @brief Validates optional `RFC 9112 §7.1.2` trailer headers following the zero-length chunk.
/// @param[in] bodyView Raw wire bytes starting after `\r\n\r\n`.
/// @param[in] pos Byte cursor immediately after the terminating `0\r\n` line.
/// @return Final `ChunkScanResult`.
/// @throws None (noexcept).
/// @satisfies HTTP-005-02
[[nodiscard]] ChunkScanResult scanChunkedTrailers(std::string_view bodyView, std::size_t pos) noexcept
{
    const std::size_t trailerStart = pos;
    for (;;) {
        const std::size_t lineEnd = bodyView.find("\r\n", pos);
        if (lineEnd == std::string_view::npos) {
            return (bodyView.size() - trailerStart > maxTrailerBytes)
                ? ChunkScanResult { FramingStatus::Invalid, 0, ParseErrorCode::MalformedChunkedBody }
                : ChunkScanResult { FramingStatus::NeedMoreBody, 0, std::nullopt };
        }
        if (lineEnd - trailerStart > maxTrailerBytes)
            return ChunkScanResult { FramingStatus::Invalid, 0, ParseErrorCode::MalformedChunkedBody };
        const std::string_view trailerLine = bodyView.substr(pos, lineEnd - pos);
        pos                                = lineEnd + 2;
        if (trailerLine.empty())
            return ChunkScanResult { FramingStatus::Complete, pos, std::nullopt };
        const std::size_t colon = trailerLine.find(':');
        if (!hasNoDisallowedCtl(trailerLine) || (trailerLine.find_first_of("\r\n") != std::string_view::npos)
            || (colon == std::string_view::npos) || (colon == 0) || !isValidToken(trailerLine.substr(0, colon))) {
            return ChunkScanResult { FramingStatus::Invalid, 0, ParseErrorCode::MalformedChunkedBody };
        }
    }
}

/// @brief Scans and optionally decodes a `Transfer-Encoding: chunked` body (`RFC 9112 §7.1`, `HTTP-005`).
/// @details Shared by both `inspectRequestFraming()` (`decodedOut == nullptr`) and `parseRequest()`
///          so framing status and error codes are guaranteed identical (`fuzz_http`).
/// @param[in] bodyView Raw wire bytes starting immediately after `\r\n\r\n`.
/// @param[in] maxBody Maximum permitted cumulative decoded body bytes.
/// @param[out] decodedOut Optional output string receiving decoded payload bytes.
/// @return `ChunkScanResult` indicating completeness, consumed bytes, or error.
/// @throws std::bad_alloc when appending to `decodedOut` fails.
/// @satisfies HTTP-005-02
[[nodiscard]] ChunkScanResult scanChunkedBody(
    std::string_view bodyView, std::size_t maxBody, std::string* decodedOut) noexcept(false)
{
    std::size_t pos          = 0;
    std::size_t decodedBytes = 0;
    for (;;) {
        const std::optional<ChunkScanResult> step = scanChunkBlock(bodyView, pos, decodedBytes, maxBody, decodedOut);
        if (!step)
            continue;
        if (step->status != FramingStatus::Complete)
            return *step;
        return scanChunkedTrailers(bodyView, pos);
    }
}

/// @brief Zero-copy slices of a validated HTTP/1.1 request line.
/// @satisfies HTTP-002-02
struct ParsedRequestLine {
    std::string_view method; ///< Validated HTTP method token.
    std::string_view target; ///< Non-empty request target slice.
    std::string_view version; ///< Validated HTTP version (`HTTP/1.1`).
};

/// @brief Zero-copy slices of a validated HTTP header field.
/// @satisfies HTTP-002-02
struct ParsedHeaderField {
    std::string_view name; ///< Validated header field name.
    std::string_view value; ///< Trimmed header field value.
};

/// @brief Framing metadata collected while scanning request headers.
/// @satisfies HTTP-002-02
struct HeaderFramingState {
    std::optional<std::size_t> contentLength; ///< Validated `Content-Length`, when present.
    bool isChunked { false }; ///< `true` when `Transfer-Encoding: chunked` is present.
};

/// @brief Parses and validates an HTTP/1.1 request line (`RFC 9112 §3`).
/// @param[in] requestLine Request line excluding trailing CRLF.
/// @return Validated request line slices, or `ParseErrorCode`.
/// @throws None (noexcept).
/// @satisfies HTTP-002-02
[[nodiscard]] std::expected<ParsedRequestLine, ParseErrorCode> parseRequestLine(std::string_view requestLine) noexcept
{
    const std::size_t sp1 = requestLine.find(' ');
    if ((sp1 == std::string_view::npos) || (sp1 == 0))
        return std::unexpected(ParseErrorCode::MalformedRequestLine);
    const std::size_t sp2 = requestLine.find(' ', sp1 + 1);
    if ((sp2 == std::string_view::npos) || (sp2 == sp1 + 1)
        || (requestLine.find(' ', sp2 + 1) != std::string_view::npos))
        return std::unexpected(ParseErrorCode::MalformedRequestLine);

    const std::string_view methodToken  = requestLine.substr(0, sp1);
    const std::string_view targetToken  = requestLine.substr(sp1 + 1, sp2 - sp1 - 1);
    const std::string_view versionToken = requestLine.substr(sp2 + 1);
    if (!isValidToken(methodToken) || !isValidRequestTarget(targetToken) || !hasNoDisallowedCtl(requestLine))
        return std::unexpected(ParseErrorCode::MalformedRequestLine);
    if (versionToken != "HTTP/1.1")
        return std::unexpected(ParseErrorCode::UnsupportedHttpVersion);

    return ParsedRequestLine { .method = methodToken, .target = targetToken, .version = versionToken };
}

/// @brief Updates framing metadata for `Transfer-Encoding` or `Content-Length` headers.
/// @param[in] name Validated header field name.
/// @param[in] value Trimmed header field value.
/// @param[in,out] state Accumulated framing metadata.
/// @return Error code on framing violation, otherwise `std::nullopt`.
/// @throws None (noexcept).
/// @satisfies HTTP-002-02
[[nodiscard]] std::optional<ParseErrorCode> updateFramingHeader(
    std::string_view name, std::string_view value, HeaderFramingState& state) noexcept
{
    if (equalsIgnoreCaseAscii(name, "Transfer-Encoding")) {
        if (state.isChunked || state.contentLength.has_value() || !equalsIgnoreCaseAscii(value, "chunked"))
            return ParseErrorCode::UnsupportedTransferEncoding;
        state.isChunked = true;
        return std::nullopt;
    }
    if (!equalsIgnoreCaseAscii(name, "Content-Length"))
        return std::nullopt;
    if (state.isChunked)
        return ParseErrorCode::UnsupportedTransferEncoding;
    const std::optional<std::size_t> parsedLen = parseContentLength(value);
    if (!parsedLen)
        return ParseErrorCode::InvalidContentLength;
    if (state.contentLength.has_value() && (*state.contentLength != *parsedLen))
        return ParseErrorCode::ConflictingContentLength;
    state.contentLength = *parsedLen;
    return std::nullopt;
}

/// @brief Validates one header line and updates framing metadata.
/// @param[in] line Header line excluding trailing CRLF.
/// @param[in,out] state Accumulated framing metadata.
/// @return Validated header field slices, or `ParseErrorCode`.
/// @throws None (noexcept).
/// @satisfies HTTP-002-02
[[nodiscard]] std::expected<ParsedHeaderField, ParseErrorCode> parseHeaderLine(
    std::string_view line, HeaderFramingState& state) noexcept
{
    if (!hasNoDisallowedCtl(line) || (line.find_first_of("\r\n") != std::string_view::npos))
        return std::unexpected(ParseErrorCode::MalformedHeader);
    const std::size_t colon = line.find(':');
    if ((colon == std::string_view::npos) || (colon == 0))
        return std::unexpected(ParseErrorCode::MalformedHeader);
    const std::string_view name = line.substr(0, colon);
    if (!isValidToken(name))
        return std::unexpected(ParseErrorCode::MalformedHeader);
    const std::string_view value            = trimOws(line.substr(colon + 1));
    const std::optional<ParseErrorCode> err = updateFramingHeader(name, value, state);
    if (err)
        return std::unexpected(*err);
    return ParsedHeaderField { .name = name, .value = value };
}

/// @brief Scans all header lines after the request line and extracts framing metadata.
/// @param[in] head Header section excluding the final `\r\n\r\n`.
/// @param[in] firstLineEnd Offset of the first `\r\n` in `head`.
/// @return Validated framing metadata, or `ParseErrorCode`.
/// @throws None (noexcept).
/// @satisfies HTTP-002-02
[[nodiscard]] std::expected<HeaderFramingState, ParseErrorCode> inspectHeaderSection(
    std::string_view head, std::size_t firstLineEnd) noexcept
{
    HeaderFramingState state;
    if (firstLineEnd == std::string_view::npos)
        return state;
    std::size_t pos = firstLineEnd + 2;
    while (pos < head.size()) {
        const std::size_t lineEnd = head.find("\r\n", pos);
        const std::string_view line
            = (lineEnd == std::string_view::npos) ? head.substr(pos) : head.substr(pos, lineEnd - pos);
        const std::expected<ParsedHeaderField, ParseErrorCode> field = parseHeaderLine(line, state);
        if (!field)
            return std::unexpected(field.error());
        if (lineEnd == std::string_view::npos)
            break;
        pos = lineEnd + 2;
    }
    return state;
}

/// @brief Parses all header lines after the request line into `headersOut`.
/// @param[in] head Header section excluding the final `\r\n\r\n`.
/// @param[in] firstLineEnd Offset of the first `\r\n` in `head`.
/// @param[out] headersOut Destination vector for parsed headers.
/// @return Validated framing metadata, or `ParseErrorCode`.
/// @throws std::bad_alloc when appending to `headersOut` fails.
/// @satisfies HTTP-002-02
[[nodiscard]] std::expected<HeaderFramingState, ParseErrorCode> parseHeaderSection(
    std::string_view head, std::size_t firstLineEnd, std::vector<Header>& headersOut)
{
    HeaderFramingState state;
    if (firstLineEnd == std::string_view::npos)
        return state;
    std::size_t pos = firstLineEnd + 2;
    while (pos < head.size()) {
        const std::size_t lineEnd = head.find("\r\n", pos);
        const std::string_view line
            = (lineEnd == std::string_view::npos) ? head.substr(pos) : head.substr(pos, lineEnd - pos);
        const std::expected<ParsedHeaderField, ParseErrorCode> field = parseHeaderLine(line, state);
        if (!field)
            return std::unexpected(field.error());
        headersOut.push_back(Header { .name = std::string(field->name), .value = std::string(field->value) });
        if (lineEnd == std::string_view::npos)
            break;
        pos = lineEnd + 2;
    }
    return state;
}

/// @brief Evaluates request body completeness after header validation.
/// @param[in] raw Full accumulated request bytes.
/// @param[in] bodyStart Offset of the first body byte after `\r\n\r\n`.
/// @param[in] state Validated header framing metadata.
/// @param[in] maxBody Maximum permitted decoded body length.
/// @return `RequestFraming` describing readiness or framing error.
/// @throws None (noexcept).
/// @satisfies HTTP-005-02
[[nodiscard]] RequestFraming inspectBodyFraming(
    std::string_view raw, std::size_t bodyStart, const HeaderFramingState& state, std::size_t maxBody) noexcept
{
    if (state.isChunked) {
        const ChunkScanResult scan = scanChunkedBody(raw.substr(bodyStart), maxBody, nullptr);
        if (scan.status == FramingStatus::Invalid)
            return RequestFraming { .status = FramingStatus::Invalid, .expectedTotalBytes = 0, .error = scan.error };
        if (scan.status == FramingStatus::NeedMoreBody) {
            return RequestFraming {
                .status = FramingStatus::NeedMoreBody, .expectedTotalBytes = 0, .error = std::nullopt
            };
        }
        return RequestFraming { .status = FramingStatus::Complete,
            .expectedTotalBytes         = bodyStart + scan.consumedBytes,
            .error                      = std::nullopt };
    }
    const std::size_t bodyLen = state.contentLength.value_or(0);
    if ((bodyLen > maxBody) || (bodyLen > std::numeric_limits<std::size_t>::max() - bodyStart)) {
        return RequestFraming {
            .status = FramingStatus::Invalid, .expectedTotalBytes = 0, .error = ParseErrorCode::BodyTooLarge
        };
    }
    const std::size_t totalBytes = bodyStart + bodyLen;
    if (raw.size() < totalBytes) {
        return RequestFraming {
            .status = FramingStatus::NeedMoreBody, .expectedTotalBytes = totalBytes, .error = std::nullopt
        };
    }
    return RequestFraming {
        .status = FramingStatus::Complete, .expectedTotalBytes = totalBytes, .error = std::nullopt
    };
}

/// @brief Decodes or slices the request body according to validated framing metadata.
/// @param[in] raw Full request buffer.
/// @param[in] bodyStart Offset of the first body byte after `\r\n\r\n`.
/// @param[in] state Validated header framing metadata.
/// @param[in] maxBody Maximum permitted body size in bytes.
/// @return Decoded body bytes, or `ParseErrorCode`.
/// @throws std::bad_alloc when allocating the body string fails.
/// @satisfies HTTP-005-02
[[nodiscard]] std::expected<std::string, ParseErrorCode> parseRequestBody(
    std::string_view raw, std::size_t bodyStart, const HeaderFramingState& state, std::size_t maxBody)
{
    if (state.isChunked) {
        std::string decoded;
        const ChunkScanResult scan = scanChunkedBody(raw.substr(bodyStart), maxBody, &decoded);
        if (scan.status == FramingStatus::Invalid)
            return std::unexpected(scan.error.value_or(ParseErrorCode::MalformedChunkedBody));
        if (scan.status == FramingStatus::NeedMoreBody)
            return std::unexpected(ParseErrorCode::Incomplete);
        return decoded;
    }
    const std::size_t bodyLen = state.contentLength.value_or(0);
    if (bodyLen > maxBody)
        return std::unexpected(ParseErrorCode::BodyTooLarge);
    if (raw.size() - bodyStart < bodyLen)
        return std::unexpected(ParseErrorCode::Incomplete);
    return std::string(raw.substr(bodyStart, bodyLen));
}

} // namespace

/// @satisfies HTTP-005-02
RequestFraming inspectRequestFraming(std::string_view raw, std::size_t maxHeaders, std::size_t maxBody) noexcept
{
    const std::size_t headerEnd = raw.find("\r\n\r\n");
    if (headerEnd == std::string_view::npos) {
        if (raw.size() > maxHeaders) {
            return RequestFraming { .status = FramingStatus::Invalid,
                .expectedTotalBytes         = 0,
                .error                      = ParseErrorCode::HeaderSectionTooLarge };
        }
        return RequestFraming {};
    }
    if (headerEnd > maxHeaders) {
        return RequestFraming {
            .status = FramingStatus::Invalid, .expectedTotalBytes = 0, .error = ParseErrorCode::HeaderSectionTooLarge
        };
    }

    const std::string_view head        = raw.substr(0, headerEnd);
    const std::size_t firstLineEnd     = head.find("\r\n");
    const std::string_view requestLine = (firstLineEnd == std::string_view::npos) ? head : head.substr(0, firstLineEnd);

    const std::expected<ParsedRequestLine, ParseErrorCode> line = parseRequestLine(requestLine);
    if (!line)
        return RequestFraming { .status = FramingStatus::Invalid, .expectedTotalBytes = 0, .error = line.error() };

    const std::expected<HeaderFramingState, ParseErrorCode> state = inspectHeaderSection(head, firstLineEnd);
    if (!state)
        return RequestFraming { .status = FramingStatus::Invalid, .expectedTotalBytes = 0, .error = state.error() };

    return inspectBodyFraming(raw, headerEnd + 4, *state, maxBody);
}

/// @satisfies HTTP-005-02
std::expected<Request, ParseErrorCode> parseRequest(std::string_view raw, std::size_t maxHeaders, std::size_t maxBody)
{
    const std::size_t headerEnd = raw.find("\r\n\r\n");
    if (headerEnd == std::string_view::npos) {
        if (raw.size() > maxHeaders)
            return std::unexpected(ParseErrorCode::HeaderSectionTooLarge);
        return std::unexpected(ParseErrorCode::Incomplete);
    }
    if (headerEnd > maxHeaders)
        return std::unexpected(ParseErrorCode::HeaderSectionTooLarge);

    const std::string_view head        = raw.substr(0, headerEnd);
    const std::size_t firstLineEnd     = head.find("\r\n");
    const std::string_view requestLine = (firstLineEnd == std::string_view::npos) ? head : head.substr(0, firstLineEnd);

    const std::expected<ParsedRequestLine, ParseErrorCode> line = parseRequestLine(requestLine);
    if (!line)
        return std::unexpected(line.error());

    Request req;
    req.method  = parseMethod(line->method);
    req.target  = std::string(line->target);
    req.version = std::string(line->version);

    const std::expected<HeaderFramingState, ParseErrorCode> state = parseHeaderSection(head, firstLineEnd, req.headers);
    if (!state)
        return std::unexpected(state.error());

    std::expected<std::string, ParseErrorCode> body = parseRequestBody(raw, headerEnd + 4, *state, maxBody);
    if (!body)
        return std::unexpected(body.error());

    req.body = std::move(*body);
    return req;
}

/// @satisfies HTTP-005-02
std::expected<std::string_view, BearerErrorCode> extractBearerToken(const Request& request) noexcept
{
    const std::optional<std::string_view> authHeader = request.findHeader("Authorization");
    if (!authHeader)
        return std::unexpected(BearerErrorCode::MissingHeader);

    const std::size_t space = authHeader->find(' ');
    if (space == std::string_view::npos)
        return std::unexpected(BearerErrorCode::InvalidScheme);

    const std::string_view scheme = authHeader->substr(0, space);
    if (!equalsIgnoreCaseAscii(scheme, "Bearer"))
        return std::unexpected(BearerErrorCode::InvalidScheme);

    const std::string_view token = trimOws(authHeader->substr(space + 1));
    if (token.empty())
        return std::unexpected(BearerErrorCode::EmptyToken);
    if (!isValidB64Token(token))
        return std::unexpected(BearerErrorCode::InvalidTokenCharacter);

    return token;
}

/// @satisfies HTTP-005-02
std::string_view describeParseError(ParseErrorCode code) noexcept
{
    switch (code) {
    case ParseErrorCode::Incomplete:
        return "Incomplete HTTP/1.1 request";
    case ParseErrorCode::MalformedRequestLine:
        return "Malformed HTTP/1.1 request line";
    case ParseErrorCode::UnsupportedHttpVersion:
        return "Unsupported HTTP version (expected HTTP/1.1)";
    case ParseErrorCode::MalformedHeader:
        return "Malformed HTTP header field";
    case ParseErrorCode::HeaderSectionTooLarge:
        return "HTTP header section exceeded maximum size";
    case ParseErrorCode::InvalidContentLength:
        return "Invalid Content-Length header value";
    case ParseErrorCode::ConflictingContentLength:
        return "Conflicting duplicate Content-Length headers";
    case ParseErrorCode::BodyTooLarge:
        return "HTTP request body exceeded maximum size";
    case ParseErrorCode::UnsupportedTransferEncoding:
        return "Unsupported Transfer-Encoding or combined Transfer-Encoding/Content-Length";
    case ParseErrorCode::MalformedChunkedBody:
        return "Malformed Transfer-Encoding: chunked request body";
    // misra-cpp23-exempt: MISRA-M23-026 (std-byteswap-unreachable) - case terminates explicitly
    default:
        std::unreachable();
    }
}

/// @satisfies HTTP-005-02
std::string_view describeBearerError(BearerErrorCode code) noexcept
{
    switch (code) {
    case BearerErrorCode::MissingHeader:
        return "Missing Authorization header";
    case BearerErrorCode::InvalidScheme:
        return "Authorization scheme must be Bearer";
    case BearerErrorCode::EmptyToken:
        return "Bearer token must not be empty";
    case BearerErrorCode::InvalidTokenCharacter:
        return "Bearer token contains invalid RFC 6750 characters";
    // misra-cpp23-exempt: MISRA-M23-026 (std-byteswap-unreachable) - case terminates explicitly
    default:
        std::unreachable();
    }
}

} // namespace http
