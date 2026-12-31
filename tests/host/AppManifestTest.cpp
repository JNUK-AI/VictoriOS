#include "victorios/sys/AppManifest.hpp"

#include <gtest/gtest.h>
#include <string_view>

namespace {

/// @brief Convert a string view into an immutable byte span.
/// @param text Input ASCII text.
/// @return Byte span referencing `text`.
victorios::types::Span<const uint8_t> toSpan(std::string_view text) noexcept
{
    return victorios::types::Span<const uint8_t>(
        static_cast<const uint8_t*>(static_cast<const void*>(text.data())), text.size());
}

} // namespace

TEST(AppManifestTest, ValidatesAllThirteenRestrictedSchemaKeywords)
{
    const std::string_view validSchema = "{"
                                         "\"type\":\"object\","
                                         "\"additionalProperties\":false,"
                                         "\"required\":[\"name\",\"tags\"],"
                                         "\"properties\":{"
                                         "\"name\":{\"type\":\"string\",\"minLength\":1,\"maxLength\":32},"
                                         "\"ver\":{\"const\":1},"
                                         "\"mode\":{\"type\":\"string\",\"enum\":[\"a\",\"b\"]},"
                                         "\"count\":{\"type\":\"integer\",\"minimum\":0,\"maximum\":10},"
                                         "\"tags\":{\"type\":\"array\",\"minItems\":0,\"maxItems\":4,"
                                         "\"items\":{\"type\":\"string\"}}"
                                         "}}";
    EXPECT_EQ(victorios::sys::AppManifestParser::validateSchemaKeywords(toSpan(validSchema)),
        victorios::sys::ManifestError::Ok);
    EXPECT_EQ(
        victorios::sys::AppManifestParser::validateSchemaKeywords(toSpan("{}")), victorios::sys::ManifestError::Ok);
    EXPECT_EQ(victorios::sys::AppManifestParser::validateSchemaKeywords(toSpan("{\"properties\":{}}")),
        victorios::sys::ManifestError::Ok);
}

TEST(AppManifestTest, RejectsForbiddenSchemaKeywordsAndSyntaxErrors)
{
    EXPECT_EQ(victorios::sys::AppManifestParser::validateSchemaKeywords(toSpan("")),
        victorios::sys::ManifestError::EmptyInput);
    EXPECT_EQ(victorios::sys::AppManifestParser::validateSchemaKeywords(toSpan("{\"$schema\":\"draft-07\"}")),
        victorios::sys::ManifestError::UnsupportedKeyword);
    EXPECT_EQ(victorios::sys::AppManifestParser::validateSchemaKeywords(toSpan("{\"description\":\"no\"}")),
        victorios::sys::ManifestError::UnsupportedKeyword);
    EXPECT_EQ(victorios::sys::AppManifestParser::validateSchemaKeywords(toSpan("{\"oneOf\":[]}")),
        victorios::sys::ManifestError::UnsupportedKeyword);
    EXPECT_EQ(victorios::sys::AppManifestParser::validateSchemaKeywords(toSpan("{\"type\":")),
        victorios::sys::ManifestError::SyntaxError);
    EXPECT_EQ(victorios::sys::AppManifestParser::validateSchemaKeywords(
                  toSpan("{\"items\":{\"items\":{\"items\":{\"items\":{\"items\":{\"items\":{\"items\":{\"items\":{"
                         "\"type\":\"string\"}}}}}}}}}")),
        victorios::sys::ManifestError::BoundsExceeded);
}

TEST(AppManifestTest, ParsesValidManifestWithAllPledgeAndSocketVariants)
{
    const std::string_view json
        = "{"
          "\"name\":\"herald\","
          "\"version\":1,"
          "\"pledge\":[\"stdio\",\"compute\",\"loopback\",\"net_client\",\"net_server\","
          "\"fs_read\",\"fs_write\",\"exec\",\"ipc\",\"clock\"],"
          "\"unveil\":[{\"path\":\"/usr/share/bosun\",\"rights\":\"rwcx\"}],"
          "\"sockets\":["
          "{\"protocol\":\"tcp\",\"direction\":\"loopback\",\"port\":8080,\"loopback_only\":true},"
          "{\"protocol\":\"udp\",\"direction\":\"outbound\",\"port\":53,\"loopback_only\":false},"
          "{\"protocol\":\"tcp\",\"direction\":\"inbound\",\"port\":443,\"loopback_only\":false}"
          "]"
          "}";
    victorios::sys::AppManifest out {};
    EXPECT_EQ(victorios::sys::AppManifestParser::parseManifest(toSpan(json), out), victorios::sys::ManifestError::Ok);
    EXPECT_STREQ(out.name, "herald");
    EXPECT_EQ(out.version, 1U);
    EXPECT_EQ(out.pledgeMask, 0x3FFU);
    EXPECT_EQ(out.unveilCount, 1U);
    EXPECT_EQ(out.unveils[0].rightsMask, 0x0FU);
    EXPECT_EQ(out.socketCount, 3U);
    EXPECT_EQ(out.sockets[0].port, 8080U);
    EXPECT_TRUE(out.sockets[0].loopbackOnly);
    EXPECT_EQ(out.sockets[1].protocol, 2U);
    EXPECT_EQ(out.sockets[2].direction, 1U);

    const std::string_view emptyArrays
        = "{\"name\":\"min\",\"version\":1,\"pledge\":[\"stdio\"],\"unveil\":[],\"sockets\":[]}";
    EXPECT_EQ(
        victorios::sys::AppManifestParser::parseManifest(toSpan(emptyArrays), out), victorios::sys::ManifestError::Ok);
}

TEST(AppManifestTest, RejectsInvalidManifestsAndBoundsOverflow)
{
    victorios::sys::AppManifest out {};
    EXPECT_EQ(
        victorios::sys::AppManifestParser::parseManifest(toSpan(""), out), victorios::sys::ManifestError::EmptyInput);
    EXPECT_EQ(victorios::sys::AppManifestParser::parseManifest(toSpan("{}"), out),
        victorios::sys::ManifestError::MissingRequired);
    EXPECT_EQ(victorios::sys::AppManifestParser::parseManifest(toSpan("{\"extra\":1}"), out),
        victorios::sys::ManifestError::UnsupportedKeyword);
    EXPECT_EQ(victorios::sys::AppManifestParser::parseManifest(
                  toSpan("{\"name\":\"a\",\"version\":2,\"pledge\":[\"stdio\"],\"unveil\":[],\"sockets\":[]}"), out),
        victorios::sys::ManifestError::InvalidValue);
    EXPECT_EQ(victorios::sys::AppManifestParser::parseManifest(
                  toSpan("{\"name\":\"a\",\"version\":1,\"pledge\":[\"bogus\"],\"unveil\":[],\"sockets\":[]}"), out),
        victorios::sys::ManifestError::InvalidValue);
    EXPECT_EQ(victorios::sys::AppManifestParser::parseManifest(
                  toSpan("{\"name\":\"a\",\"version\":1,\"pledge\":[\"stdio\"],"
                         "\"unveil\":[{\"path\":\"relative\",\"rights\":\"r\"}],\"sockets\":[]}"),
                  out),
        victorios::sys::ManifestError::InvalidValue);
    EXPECT_EQ(victorios::sys::AppManifestParser::parseManifest(
                  toSpan("{\"name\":\"a\",\"version\":1,\"pledge\":[\"stdio\"],"
                         "\"unveil\":[{\"path\":\"/ok\",\"rights\":\"z\"}],\"sockets\":[]}"),
                  out),
        victorios::sys::ManifestError::InvalidValue);
    EXPECT_EQ(victorios::sys::AppManifestParser::parseManifest(
                  toSpan("{\"name\":\"a\",\"version\":1,\"pledge\":[\"stdio\"],\"unveil\":[],"
                         "\"sockets\":[{\"protocol\":\"tcp\",\"direction\":\"loopback\",\"port\":8080,"
                         "\"loopback_only\":false}]}"),
                  out),
        victorios::sys::ManifestError::InvalidValue);
    EXPECT_EQ(victorios::sys::AppManifestParser::parseManifest(
                  toSpan("{\"name\":\"a\",\"version\":1,\"pledge\":[\"stdio\"],\"unveil\":[],"
                         "\"sockets\":[{\"protocol\":\"tcp\",\"direction\":\"inbound\",\"port\":70000,"
                         "\"loopback_only\":false}]}"),
                  out),
        victorios::sys::ManifestError::BoundsExceeded);
    EXPECT_EQ(
        victorios::sys::AppManifestParser::parseManifest(
            toSpan("{\"name\":\"a\",\"version\":1,\"pledge\":[\"stdio\"],\"unveil\":[],\"sockets\":[]} junk"), out),
        victorios::sys::ManifestError::SyntaxError);
    EXPECT_EQ(victorios::sys::AppManifestParser::parseManifest(
                  toSpan("{\"name\":\"abcdefghijklmnopqrstuvwxyz0123456\",\"version\":1,"
                         "\"pledge\":[\"stdio\"],\"unveil\":[],\"sockets\":[]}"),
                  out),
        victorios::sys::ManifestError::BoundsExceeded);

    victorios::sys::AppManifest badCounts {};
    badCounts.name[0]     = 'x';
    badCounts.version     = 1U;
    badCounts.pledgeMask  = 1U;
    badCounts.unveilCount = victorios::sys::kMaxManifestUnveils + 1U;
    EXPECT_EQ(victorios::sys::AppManifestParser::validate(badCounts), victorios::sys::ManifestError::BoundsExceeded);
}
