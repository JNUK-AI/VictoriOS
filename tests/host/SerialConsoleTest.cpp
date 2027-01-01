#include "victorios/hal/SerialConsole.hpp"

#include <gtest/gtest.h>
#include <string>
#include <utility>
#include <vector>

namespace {

struct MockPortIo {
    static inline std::vector<std::pair<uint16_t, uint8_t>> writes {};
    static inline std::vector<uint8_t> statusSequence {};
    static inline size_t statusIndex = 0U;

    static void reset()
    {
        writes.clear();
        statusSequence.clear();
        statusIndex = 0U;
    }

    static void writeByte(uint16_t port, uint8_t value) noexcept
    {
        writes.emplace_back(port, value);
    }

    static uint8_t readByte(uint16_t port) noexcept
    {
        if (port == victorios::hal::kCom1BasePort + victorios::hal::kUartRegLineStatus
            && statusIndex < statusSequence.size())
            return statusSequence[statusIndex++];
        if (port == victorios::hal::kCom1BasePort + victorios::hal::kUartRegData && rxIndex < rxSequence.size())
            return rxSequence[rxIndex++];
        return victorios::hal::kUartLsrTransmitEmpty;
    }
    static inline std::vector<uint8_t> rxSequence {};
    static inline size_t rxIndex = 0U;
};

static_assert(victorios::hal::PortIoDevice<MockPortIo>);

std::string extractTransmittedText()
{
    std::string out;
    for (const auto& [port, value] : MockPortIo::writes) {
        if (port == victorios::hal::kCom1BasePort + victorios::hal::kUartRegData)
            out.push_back(static_cast<char>(value));
    }
    return out;
}

} // namespace

TEST(SerialConsoleTest, InitializesUart16550WithExpectedSequence)
{
    MockPortIo::reset();
    const victorios::hal::SerialConsole<MockPortIo> console;
    console.initialize();

    const std::vector<std::pair<uint16_t, uint8_t>> expected {
        { 0x3F9U, 0x00U },
        { 0x3FBU, 0x80U },
        { 0x3F8U, 0x01U },
        { 0x3F9U, 0x00U },
        { 0x3FBU, 0x03U },
        { 0x3FAU, 0xC7U },
        { 0x3FCU, 0x0BU },
    };
    EXPECT_EQ(MockPortIo::writes, expected);
}

TEST(SerialConsoleTest, TranslatesNewlinesAndPollsLineStatus)
{
    MockPortIo::reset();
    MockPortIo::statusSequence = { 0x00U, 0x00U, 0x20U };

    const victorios::hal::SerialConsole<MockPortIo> console;
    console.writeString("Hi\n");
    console.writeHex(0x1234ABCDULL);

    EXPECT_EQ(MockPortIo::statusIndex, 3U);
    EXPECT_EQ(extractTransmittedText(), "Hi\r\n0x000000001234abcd");

    MockPortIo::reset();
    MockPortIo::rxIndex        = 0U;
    MockPortIo::rxSequence     = { '\r', 'a' };
    MockPortIo::statusSequence = { 0x00U, 0x01U, 0x01U };

    char ch = '\0';
    EXPECT_FALSE(console.tryReadChar(ch));
    EXPECT_TRUE(console.tryReadChar(ch));
    EXPECT_EQ(ch, '\n');
    EXPECT_TRUE(console.tryReadChar(ch));
    EXPECT_EQ(ch, 'a');

    // Busy UART times out after kUartTxPollLimit and latches tx fault flag.
    MockPortIo::reset();
    MockPortIo::statusSequence.assign(victorios::hal::kUartTxPollLimit + 2U, 0x00U);
    const victorios::hal::SerialConsole<MockPortIo> stuck;
    stuck.writeString("X");
    EXPECT_TRUE(stuck.hasTxFault());
    EXPECT_TRUE(MockPortIo::writes.empty());
    stuck.clearTxFault();
    EXPECT_FALSE(stuck.hasTxFault());
}
