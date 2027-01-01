#include "http/Parser.hpp"
#include "http/ResponseWriter.hpp"
#include "http/Types.hpp"
#include <gtest/gtest.h>

#include <cstdlib>
#include <iostream>
#include <string>
#include <string_view>

/// @brief Minimal standalone test helpers for `lib/http` (`REQ-007`, `REQ-010`, `REQ-011`).
/// @details Uses only the C++23 standard library (`ISO/IEC 14882:2024`) with zero third-party
///          testing frameworks.
namespace {

/// @brief Verifies a boolean test condition and aborts with diagnostics on failure.
/// @details Reports the failed assertion label to `std::cerr` and exits with `EXIT_FAILURE`.
/// @param[in] condition Predicate expected to evaluate to `true`.
/// @param[in] label Descriptive assertion label.
/// @throws None (stops process on failure).
void expect(bool condition, std::string_view label)
{
    EXPECT_TRUE(condition) << label;
}

/// @brief Tests valid HTTP/1.1 request parsing and case-insensitive header lookup (`REQ-001`, `HTTP-001`).
/// @details Exercises `POST` with JSON body and `Content-Length`, plus `GET` without body.
/// @throws None (aborts via `expect` on failure).
void testParseValidRequests()
{
    const std::string_view rawPost = "POST /v1/chat/completions HTTP/1.1\r\n"
                                     "Host: localhost:8080\r\n"
                                     "authorization: Bearer sk-test.token_123=\r\n"
                                     "content-type: application/json\r\n"
                                     "Content-Length: 13\r\n"
                                     "\r\n"
                                     "{\"model\":\"x\"}";

    const auto req = http::parseRequest(rawPost);
    expect(req.has_value(), "parse valid POST request");
    expect(req->method == http::Method::Post, "method is POST");
    expect(http::methodName(req->method) == "POST", "methodName POST");
    expect(req->target == "/v1/chat/completions", "target parsed");
    expect(req->version == "HTTP/1.1", "version parsed");
    expect(req->body == R"({"model":"x"})", "body parsed with exact Content-Length");
    expect(req->findHeader("Content-Type") == "application/json", "case-insensitive header lookup");
    expect(!req->findHeader("X-Missing").has_value(), "missing header returns nullopt");

    const std::string_view rawGet = "GET /health HTTP/1.1\r\nHost: localhost\r\n\r\n";
    const auto getReq             = http::parseRequest(rawGet);
    expect(getReq.has_value() && getReq->method == http::Method::Get && getReq->body.empty(), "parse GET without body");
}

/// @brief Tests rejection of every HTTP/1.1 parse error category (`REQ-001`, `REQ-004`, `HTTP-001`).
/// @details Covers incomplete data, bad request lines, HTTP/1.0, malformed headers, oversized
///          headers/bodies, invalid/conflicting Content-Length, and Transfer-Encoding.
/// @throws None (aborts via `expect` on failure).
void testParseErrors()
{
    expect(http::parseRequest("POST /v1/chat/completions HTTP/1.1\r\n").error() == http::ParseErrorCode::Incomplete,
        "incomplete headers");
    expect(http::parseRequest("POST /v1 HTTP/1.1\r\nContent-Length: 5\r\n\r\nabc").error()
            == http::ParseErrorCode::Incomplete,
        "incomplete body");
    expect(http::parseRequest("BADLINE\r\n\r\n").error() == http::ParseErrorCode::MalformedRequestLine,
        "malformed request line");
    expect(http::parseRequest("POST /v1 HTTP/1.0\r\n\r\n").error() == http::ParseErrorCode::UnsupportedHttpVersion,
        "unsupported HTTP/1.0");
    expect(
        http::parseRequest("POST /v1 HTTP/1.1\r\nBadHeader\r\n\r\n").error() == http::ParseErrorCode::MalformedHeader,
        "header missing colon");
    expect(http::parseRequest("POST /v1 HTTP/1.1\r\nA: 123456\r\n\r\n", 10).error()
            == http::ParseErrorCode::HeaderSectionTooLarge,
        "header section too large");
    expect(http::parseRequest("POST /v1 HTTP/1.1\r\nContent-Length: abc\r\n\r\n").error()
            == http::ParseErrorCode::InvalidContentLength,
        "invalid Content-Length");
    expect(http::parseRequest("POST /v1 HTTP/1.1\r\nContent-Length: 1\r\nContent-Length: 2\r\n\r\nab").error()
            == http::ParseErrorCode::ConflictingContentLength,
        "conflicting Content-Length");
    expect(http::parseRequest("POST /v1 HTTP/1.1\r\nContent-Length: 100\r\n\r\n", http::maxHeaderBytes, 10).error()
            == http::ParseErrorCode::BodyTooLarge,
        "body too large");
    expect(http::parseRequest("POST /v1 HTTP/1.1\r\nTransfer-Encoding: gzip\r\n\r\n").error()
            == http::ParseErrorCode::UnsupportedTransferEncoding,
        "reject unsupported Transfer-Encoding: gzip");
    expect(
        http::parseRequest("POST /v1 HTTP/1.1\r\nTransfer-Encoding: chunked\r\nContent-Length: 5\r\n\r\nhello").error()
            == http::ParseErrorCode::UnsupportedTransferEncoding,
        "reject TE+CL smuggling");
    expect(!http::describeParseError(http::ParseErrorCode::MalformedChunkedBody).empty(),
        "describeParseError chunked non-empty");
    expect(!http::describeParseError(http::ParseErrorCode::MalformedHeader).empty(), "describeParseError non-empty");
}

/// @brief Tests `http::extractBearerToken` per `RFC 6750 §2.1` (`REQ-004`, `HTTP-002`).
/// @details Covers case-insensitive `Bearer` scheme, valid `b64token`, and all error cases.
/// @throws None (aborts via `expect` on failure).
void testBearerExtraction()
{
    http::Request req;
    expect(http::extractBearerToken(req).error() == http::BearerErrorCode::MissingHeader, "missing Authorization");

    req.headers.push_back({ "Authorization", "Basic abc" });
    expect(http::extractBearerToken(req).error() == http::BearerErrorCode::InvalidScheme, "reject Basic scheme");

    req.headers.clear();
    req.headers.push_back({ "Authorization", "Bearer   " });
    expect(http::extractBearerToken(req).error() == http::BearerErrorCode::EmptyToken, "reject empty Bearer token");

    req.headers.clear();
    req.headers.push_back({ "Authorization", "Bearer bad token!" });
    expect(http::extractBearerToken(req).error() == http::BearerErrorCode::InvalidTokenCharacter,
        "reject invalid token characters");

    req.headers.clear();
    req.headers.push_back({ "authorization", "bEaReR AbC-123._~+/==" });
    const auto tok = http::extractBearerToken(req);
    expect(tok.has_value() && *tok == "AbC-123._~+/==", "case-insensitive Bearer extraction succeeds");
    expect(!http::describeBearerError(http::BearerErrorCode::MissingHeader).empty(), "describeBearerError non-empty");
}

/// @brief Tests `http::ResponseWriter` non-streaming and SSE commit lifecycles (`REQ-003`, `REQ-004`, `HTTP-003`).
/// @details Verifies irreversible header commitment (`NoErrorAfterSSECommitInv` / `RFC 9112 §6`)
///          and CR/LF rejection in header values.
/// @throws None (aborts via `expect` on failure).
void testResponseWriter()
{
    http::ResponseWriter nonStream;
    expect(nonStream.state() == http::WriterState::Open, "initial writer state Open");
    expect(!nonStream.headersCommitted(), "initial headersCommitted false");
    expect(!nonStream.committedStatus().has_value(), "initial committedStatus empty");

    expect(nonStream.writeStreamChunk("x").error() == http::WriteErrorCode::NotCommitted,
        "writeStreamChunk rejected while Open");
    expect(nonStream.closeStream().error() == http::WriteErrorCode::NotCommitted, "closeStream rejected while Open");
    expect(nonStream.writeResponse(http::StatusCode::Ok, "text/plain\r\nEvil: 1", "hi").error()
            == http::WriteErrorCode::InvalidHeaderValue,
        "reject CR/LF in Content-Type");

    const auto resp = nonStream.writeResponse(http::StatusCode::BadRequest, "application/json", R"({"error":{}})");
    expect(resp.has_value(), "writeResponse succeeds");
    expect(resp->starts_with("HTTP/1.1 400 Bad Request\r\n"), "status line formatted");
    expect(resp->find("Content-Length: 12\r\n") != std::string::npos, "Content-Length formatted");
    expect(nonStream.state() == http::WriterState::Closed, "non-stream state Closed");
    expect(nonStream.headersCommitted(), "non-stream headersCommitted true");
    expect(nonStream.committedStatus() == http::StatusCode::BadRequest, "committedStatus recorded");
    expect(
        nonStream.writeResponse(http::StatusCode::Ok, "text/plain", "x").error() == http::WriteErrorCode::AlreadyClosed,
        "cannot write after close");

    http::ResponseWriter streamWriter;
    const auto headers = streamWriter.commitEventStreamHeaders();
    expect(headers.has_value(), "commitEventStreamHeaders succeeds");
    expect(headers->find("HTTP/1.1 200 OK\r\n") == 0, "SSE status 200 OK");
    expect(headers->find("Content-Type: text/event-stream\r\n") != std::string::npos, "SSE Content-Type");
    expect(streamWriter.state() == http::WriterState::Committed, "stream state Committed");
    expect(streamWriter.committedStatus() == http::StatusCode::Ok, "StreamAlways200Inv");

    // Once committed, HTTP 500 or any status override MUST fail (NoErrorAfterSSECommitInv).
    expect(streamWriter.writeResponse(http::StatusCode::InternalServerError, "application/json", "{}").error()
            == http::WriteErrorCode::AlreadyCommitted,
        "forbid HTTP 500 after SSE header commit");
    expect(streamWriter.commitEventStreamHeaders().error() == http::WriteErrorCode::AlreadyCommitted,
        "forbid double commit");

    const auto chunk = streamWriter.writeStreamChunk("data: [DONE]\n\n");
    expect(chunk.has_value() && *chunk == "data: [DONE]\n\n", "writeStreamChunk passes chunk through");
    expect(streamWriter.closeStream().has_value(), "closeStream succeeds");
    expect(streamWriter.state() == http::WriterState::Closed, "stream state Closed");
    expect(streamWriter.writeStreamChunk("late").error() == http::WriteErrorCode::AlreadyClosed,
        "forbid stream write after close");
    expect(!http::describeWriteError(http::WriteErrorCode::AlreadyCommitted).empty(), "describeWriteError non-empty");
}

/// @brief Tests zero-allocation `http::inspectRequestFraming` for multi-packet reads (`REQ-001`, `REQ-004`,
/// `HTTP-001`).
/// @throws None (aborts via `expect` on failure).
void testInspectRequestFraming()
{
    const auto partialHead = http::inspectRequestFraming("POST /v1/chat/completions HTTP/1.1\r\nHost: x\r\n");
    expect(partialHead.status == http::FramingStatus::NeedMoreHeaders && !partialHead.error.has_value(),
        "framing need more headers");

    const auto splitSep = http::inspectRequestFraming("POST /v1/chat/completions HTTP/1.1\r\nHost: x\r\n\r");
    expect(splitSep.status == http::FramingStatus::NeedMoreHeaders, "framing split CRLFCRLF");

    const auto bigHead = http::inspectRequestFraming("POST /v1 HTTP/1.1\r\nA: 1234567890\r\n", 16);
    expect(
        bigHead.status == http::FramingStatus::Invalid && bigHead.error == http::ParseErrorCode::HeaderSectionTooLarge,
        "framing header too large");

    const std::string_view partialBody = "POST /v1/chat/completions HTTP/1.1\r\nContent-Length: 10\r\n\r\nabc";
    const auto needBody                = http::inspectRequestFraming(partialBody);
    expect(needBody.status == http::FramingStatus::NeedMoreBody
            && needBody.expectedTotalBytes == (partialBody.find("\r\n\r\n") + 4 + 10) && !needBody.error.has_value(),
        "framing need more body with exact expectedTotalBytes");

    const std::string_view fullPost = "POST /v1/chat/completions HTTP/1.1\r\nContent-Length: 5\r\n\r\nhello";
    const auto completePost         = http::inspectRequestFraming(fullPost);
    expect(completePost.status == http::FramingStatus::Complete && completePost.expectedTotalBytes == fullPost.size(),
        "framing complete POST");

    const std::string_view fullGet = "GET /health HTTP/1.1\r\nHost: localhost\r\n\r\n";
    const auto completeGet         = http::inspectRequestFraming(fullGet);
    expect(completeGet.status == http::FramingStatus::Complete && completeGet.expectedTotalBytes == fullGet.size(),
        "framing complete GET");

    const auto earlyBodyTooLarge
        = http::inspectRequestFraming("POST /v1 HTTP/1.1\r\nContent-Length: 100\r\n\r\n", http::maxHeaderBytes, 16);
    expect(earlyBodyTooLarge.status == http::FramingStatus::Invalid
            && earlyBodyTooLarge.error == http::ParseErrorCode::BodyTooLarge,
        "framing rejects oversized Content-Length before body arrives");

    const auto teGzip = http::inspectRequestFraming("POST /v1 HTTP/1.1\r\nTransfer-Encoding: gzip\r\n\r\n");
    expect(teGzip.status == http::FramingStatus::Invalid
            && teGzip.error == http::ParseErrorCode::UnsupportedTransferEncoding,
        "framing rejects Transfer-Encoding: gzip");

    const auto teSmuggle
        = http::inspectRequestFraming("POST /v1 HTTP/1.1\r\nTransfer-Encoding: chunked\r\nContent-Length: 0\r\n\r\n");
    expect(teSmuggle.status == http::FramingStatus::Invalid
            && teSmuggle.error == http::ParseErrorCode::UnsupportedTransferEncoding,
        "framing rejects TE+CL smuggling");

    const auto conflictCl
        = http::inspectRequestFraming("POST /v1 HTTP/1.1\r\nContent-Length: 1\r\nContent-Length: 2\r\n\r\nab");
    expect(conflictCl.status == http::FramingStatus::Invalid
            && conflictCl.error == http::ParseErrorCode::ConflictingContentLength,
        "framing rejects conflicting Content-Length");

    const auto badCl = http::inspectRequestFraming("POST /v1 HTTP/1.1\r\nContent-Length: xyz\r\n\r\n");
    expect(badCl.status == http::FramingStatus::Invalid && badCl.error == http::ParseErrorCode::InvalidContentLength,
        "framing rejects invalid Content-Length");

    const auto badLine = http::inspectRequestFraming("BADLINE\r\n\r\n");
    expect(
        badLine.status == http::FramingStatus::Invalid && badLine.error == http::ParseErrorCode::MalformedRequestLine,
        "framing rejects malformed request line");

    const auto badVer = http::inspectRequestFraming("POST /v1 HTTP/1.0\r\n\r\n");
    expect(
        badVer.status == http::FramingStatus::Invalid && badVer.error == http::ParseErrorCode::UnsupportedHttpVersion,
        "framing rejects HTTP/1.0");

    const auto badHeader = http::inspectRequestFraming("POST /v1 HTTP/1.1\r\nNoColon\r\n\r\n");
    expect(badHeader.status == http::FramingStatus::Invalid && badHeader.error == http::ParseErrorCode::MalformedHeader,
        "framing rejects malformed header");
}

/// @brief Tests `Transfer-Encoding: chunked`, `OPTIONS`, `204 No Content`, `wantsKeepAlive()`, and extra headers
/// (`REQ-017`, `HTTP-005`).
/// @throws None (aborts via `expect` on failure).
void testChunkedKeepAliveAndCorsHeaders()
{
    // 1. Valid multi-chunk request with chunk extension and trailer.
    const std::string_view rawChunked = "POST /v1/chat/completions HTTP/1.1\r\n"
                                        "Host: localhost\r\n"
                                        "Transfer-Encoding: Chunked\r\n"
                                        "\r\n"
                                        "5;ext=1\r\nhello\r\n"
                                        "6\r\n world\r\n"
                                        "0\r\n"
                                        "X-Checksum: abc\r\n"
                                        "\r\n";

    // Incremental framing before full terminator.
    const auto partial = http::inspectRequestFraming(rawChunked.substr(0, rawChunked.size() - 6));
    expect(partial.status == http::FramingStatus::NeedMoreBody, "chunked partial returns NeedMoreBody");

    const auto full = http::inspectRequestFraming(rawChunked);
    expect(full.status == http::FramingStatus::Complete && full.expectedTotalBytes == rawChunked.size(),
        "chunked complete reports exact expectedTotalBytes");

    const auto parsed = http::parseRequest(rawChunked);
    expect(parsed.has_value() && parsed->body == "hello world", "chunked body decoded accurately");

    // 2. Chunked error cases.
    expect(http::parseRequest("POST /v1 HTTP/1.1\r\nTransfer-Encoding: chunked\r\n\r\nZZ\r\n").error()
            == http::ParseErrorCode::MalformedChunkedBody,
        "reject invalid hex chunk size");
    expect(http::parseRequest("POST /v1 HTTP/1.1\r\nTransfer-Encoding: chunked\r\n\r\n5\r\nhelloXX").error()
            == http::ParseErrorCode::MalformedChunkedBody,
        "reject missing CRLF after chunk data");
    expect(http::parseRequest("POST /v1 HTTP/1.1\r\nTransfer-Encoding: chunked\r\n\r\n10\r\n", http::maxHeaderBytes, 8)
                .error()
            == http::ParseErrorCode::BodyTooLarge,
        "reject oversized chunk before data arrives");
    expect(http::parseRequest("POST /v1 HTTP/1.1\r\nTransfer-Encoding: chunked\r\n\r\n0\r\nBadTrailer\r\n\r\n").error()
            == http::ParseErrorCode::MalformedChunkedBody,
        "reject malformed chunked trailer");

    // 3. Method::Options, StatusCode::NoContent, and wantsKeepAlive().
    const auto optReq = http::parseRequest("OPTIONS /v1/chat/completions HTTP/1.1\r\nHost: localhost\r\n\r\n");
    expect(
        optReq.has_value() && optReq->method == http::Method::Options && http::methodName(optReq->method) == "OPTIONS",
        "parse OPTIONS method");
    expect(http::wantsKeepAlive(*optReq), "HTTP/1.1 defaults to keep-alive");

    http::Request closeReq = *optReq;
    closeReq.headers.push_back({ "Connection", "upgrade, Close" });
    expect(!http::wantsKeepAlive(closeReq), "Connection: close disables keep-alive");

    // 4. ResponseWriter extra headers, 204 No Content, keep-alive, and header validation.
    const http::Header cors[] { { "Access-Control-Allow-Origin", "*" } };
    http::ResponseWriter w204;
    const auto r204 = w204.writeResponse(http::StatusCode::NoContent, "", "ignored", cors, true);
    expect(r204.has_value() && r204->starts_with("HTTP/1.1 204 No Content\r\n")
            && r204->find("Content-Length:") == std::string::npos
            && r204->find("Access-Control-Allow-Origin: *\r\n") != std::string::npos
            && r204->find("Connection: keep-alive\r\n\r\n") != std::string::npos && r204->ends_with("\r\n\r\n"),
        "204 No Content with CORS and keep-alive formatted");

    const http::Header badCors[] { { "X-Bad", "a\r\nb" } };
    http::ResponseWriter wBad;
    expect(wBad.writeResponse(http::StatusCode::Ok, "text/plain", "hi", badCors).error()
            == http::WriteErrorCode::InvalidHeaderValue,
        "reject CR/LF in extra header value");

    http::ResponseWriter wSse;
    const auto sseHdr = wSse.commitEventStreamHeaders(cors);
    expect(sseHdr.has_value() && sseHdr->find("Access-Control-Allow-Origin: *\r\n") != std::string::npos,
        "SSE headers include CORS header");
}

} // namespace

TEST(HttpTest, ParseValidRequests)
{
    testParseValidRequests();
}

TEST(HttpTest, ParseErrors)
{
    testParseErrors();
}

TEST(HttpTest, BearerExtraction)
{
    testBearerExtraction();
}

TEST(HttpTest, ResponseWriter)
{
    testResponseWriter();
}

TEST(HttpTest, InspectRequestFraming)
{
    testInspectRequestFraming();
}

TEST(HttpTest, ChunkedKeepAliveAndCorsHeaders)
{
    testChunkedKeepAliveAndCorsHeaders();
}

TEST(HttpTest, RejectsTargetCtlLeadingChunkWsAndReservedExtraHeaders)
{
    EXPECT_FALSE(http::parseRequest("GET /ok\x1b HTTP/1.1\r\nHost: localhost\r\n\r\n").has_value());
    EXPECT_FALSE(http::parseRequest("POST /x HTTP/1.1\r\nTransfer-Encoding: chunked\r\n\r\n 4\r\ntest\r\n0\r\n\r\n")
            .has_value());
    http::ResponseWriter writer;
    const http::Header bad[1] { { "Content-Length", "999" } };
    EXPECT_FALSE(writer.writeResponse(http::StatusCode::Ok, "text/plain", "hi", bad).has_value());
    http::ResponseWriter sseWriter;
    const http::Header badCc[1] { { "Cache-Control", "public" } };
    EXPECT_FALSE(sseWriter.commitEventStreamHeaders(badCc).has_value());
}
