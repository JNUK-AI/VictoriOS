#include <fstream>
#include <gtest/gtest.h>
#include <iterator>
#include <wsbc/Runtime.hpp>

namespace {
/// Read one frozen module without invoking a compiler.
std::string fixture(const char* name)
{
    std::ifstream file(std::string(WSBC_FIXTURES) + name, std::ios::binary);
    return std::string(std::istreambuf_iterator<char>(file), {});
}

/// Reject every truncated prefix and damaged header before execution.
TEST(Wsbc, Admission)
{
    auto bytes = fixture("module1.wsbc");
    ASSERT_FALSE(bytes.empty());
    for (std::size_t n = 0; n < bytes.size(); ++n)
        EXPECT_THROW(wsbc::Runtime { bytes.substr(0, n) }, std::runtime_error);
    bytes[4] = 2;
    EXPECT_THROW(wsbc::Runtime { bytes }, std::runtime_error);
}

/// Check the error and the budget reset across calls.
TEST(Wsbc, Arithmetic)
{
    wsbc::Runtime vm(fixture("module0.wsbc"));
    std::vector<wsbc::HostValue> args { wsbc::makeHostInt(8), wsbc::makeHostInt(0) };
    EXPECT_EQ(std::get<1>(vm.invoke("divide", args).result), "range_error");
    args[1]           = wsbc::makeHostInt(2);
    const auto result = vm.invoke("divide", args);
    ASSERT_TRUE(std::get<0>(result.result));
    EXPECT_EQ(std::get<1>(std::get<2>(result.result).storage()), 4);
    EXPECT_EQ(std::get<3>(result.result), 1);
}

/// Dispatch only the supplied callback and preserve its ordered transcript.
TEST(Wsbc, Capability)
{
    wsbc::Runtime vm(fixture("module1.wsbc"));
    const std::vector<wsbc::HostValue> args { wsbc::capability("explicit"), wsbc::makeHostInt(8) };
    EXPECT_EQ(std::get<1>(vm.invoke("twice", args).result), "invalid_data");
    wsbc::HostCap cap;
    cap.meta = { "explicit", true, { { "step", true, true } } };
    cap.cb   = [](const std::string& name, const std::vector<wsbc::HostValue>& values) {
        EXPECT_EQ(name, "step");
        return wsbc::makeHostInt(static_cast<std::int32_t>(std::get<1>(values.at(0).storage()) + 1));
    };
    const auto out = vm.invoke("twice", args, { { "explicit", cap } });
    ASSERT_TRUE(std::get<0>(out.result));
    EXPECT_EQ(std::get<1>(std::get<2>(out.result).storage()), 10);
    EXPECT_EQ(std::get<3>(out.result), 4);
    EXPECT_EQ(out.transcript.size(), 2U);
}

/// Reject malformed envelopes and missing bytecode at the transport boundary.
TEST(Wsbc, Envelope)
{
    for (const std::string input : { "", "{}", "{", R"({"bc_hex":"","calls":[]})" }) {
        std::string output;
        std::string diagnostic;
        EXPECT_EQ(wsbc::runBatch(input, output, diagnostic), 1);
        EXPECT_TRUE(output.empty());
        EXPECT_FALSE(diagnostic.empty());
    }
}
}

/// Preserve the mandatory space after a comma in canonical binary types.
TEST(Wsbc, CanonicalMap)
{
    auto bytes = fixture("map.wsbc");
    ASSERT_NE(bytes.find("Map<bytes, int>"), std::string::npos);
    EXPECT_NO_THROW(wsbc::Runtime { bytes });
    bytes.at(bytes.find(", ") + 1) = '\t';
    EXPECT_THROW(wsbc::Runtime { bytes }, std::runtime_error);
}
