#include "victorios/hal/Ps2Keyboard.hpp"

#include <gtest/gtest.h>
#include <queue>
#include <string>
#include <utility>

using victorios::hal::kPs2DataPort;
using victorios::hal::kPs2QueueCapacity;
using victorios::hal::kPs2ScancodeF23;
using victorios::hal::kPs2ScancodeF23Qemu;
using victorios::hal::kPs2StatusAuxData;
using victorios::hal::kPs2StatusOutputFull;
using victorios::hal::kPs2StatusPort;
using victorios::hal::Ps2Keyboard;
using victorios::hal::Ps2ScancodeDecoder;

namespace {

struct MockPs2Io {
    static inline std::queue<std::pair<uint8_t, uint8_t>> events {};

    static void clear()
    {
        while (!events.empty())
            events.pop();
    }

    static void push(uint8_t status, uint8_t data)
    {
        events.emplace(status, data);
    }

    static void writeByte(uint16_t, uint8_t) noexcept {}

    static uint8_t readByte(uint16_t port) noexcept
    {
        if (events.empty())
            return 0U;
        if (port == kPs2StatusPort)
            return events.front().first;
        if (port == kPs2DataPort) {
            const uint8_t data = events.front().second;
            events.pop();
            return data;
        }
        return 0U;
    }
};

std::string drainDecoder(Ps2ScancodeDecoder& dec)
{
    std::string out;
    char ch = '\0';
    while (dec.tryPop(ch))
        out.push_back(ch);
    return out;
}

} // namespace

TEST(Ps2KeyboardTest, DecodesUkIsoLayoutShiftCtrlAndCaps)
{
    Ps2ScancodeDecoder dec;
    dec.reset();

    // Unshifted UK keys: '\' (0x56), '#' (0x2B), '`' (0x29), 'a' (0x1E)
    dec.feedScancode(0x56U);
    dec.feedScancode(0x2BU);
    dec.feedScancode(0x29U);
    dec.feedScancode(0x1EU);
    EXPECT_EQ(drainDecoder(dec), "\\#`a");

    // Left shift + UK keys: '"' (2), '#' (3), '@' ('), '|' (0x56), '~' (0x2B)
    dec.feedScancode(0x2AU);
    dec.feedScancode(0x03U);
    dec.feedScancode(0x04U);
    dec.feedScancode(0x28U);
    dec.feedScancode(0x56U);
    dec.feedScancode(0x2BU);
    dec.feedScancode(0xAAU); // break LShift

    // Caps lock toggles letters only.
    dec.feedScancode(0x3AU);
    dec.feedScancode(0x1EU); // 'A'
    dec.feedScancode(0x36U); // right shift
    dec.feedScancode(0x1EU); // 'a'
    dec.feedScancode(0xB6U); // break RShift
    dec.feedScancode(0x3AU); // caps off
    EXPECT_EQ(drainDecoder(dec), "\"#@|~Aa");

    // Control modifier produces Ctrl-C and Ctrl-[.
    dec.feedScancode(0x1DU);
    dec.feedScancode(0x2EU); // 'c' -> 0x03
    dec.feedScancode(0x1AU); // '[' -> 0x1B
    dec.feedScancode(0x9DU);
    const std::string ctrlOut = drainDecoder(dec);
    ASSERT_EQ(ctrlOut.size(), 2U);
    EXPECT_EQ(ctrlOut[0], '\x03');
    EXPECT_EQ(ctrlOut[1], '\x1b');
}

TEST(Ps2KeyboardTest, DecodesExtendedNavigationAndCopilotKey)
{
    Ps2ScancodeDecoder dec;
    dec.reset();

    // Up, Down, Right, Left, Delete, Keypad Enter, unknown E0, and full E1 Pause/Break sequence.
    const uint8_t seq[] = { 0xE0U, 0x48U, 0xE0U, 0xC8U, 0xE0U, 0x50U, 0xE0U, 0x4DU, 0xE0U, 0x4BU, 0xE0U, 0x53U, 0xE0U,
        0x1CU, 0xE0U, 0x1DU, 0xE0U, 0x9DU, 0xE1U, 0x1DU, 0x45U, 0xE1U, 0x9DU, 0xC5U };
    for (uint8_t sc : seq)
        dec.feedScancode(sc);
    EXPECT_EQ(drainDecoder(dec), "\x1b[A\x1b[B\x1b[C\x1b[D\x1b[3~\n");
    // Verify E1 Pause did not latch LeftCtrl (pressing 'c' produces literal 'c', not Ctrl+C).
    dec.feedScancode(0x2EU);
    EXPECT_EQ(drainDecoder(dec), "c");

    // Full Copilot chord using QEMU keycodemapdb F23 scancode (0x6D).
    dec.feedScancode(0x2AU);
    dec.feedScancode(0xE0U);
    dec.feedScancode(0x5BU);
    dec.feedScancode(kPs2ScancodeF23Qemu);
    dec.feedScancode(0xEDU);
    dec.feedScancode(0xE0U);
    dec.feedScancode(0xDBU);
    dec.feedScancode(0xAAU);
    EXPECT_TRUE(dec.consumeCopilotEvent());
    EXPECT_FALSE(dec.consumeCopilotEvent());
    EXPECT_EQ(dec.copilotCount(), 1ULL);
    EXPECT_FALSE(dec.hasData());

    // Full Copilot chord using Linux atkbd F23 scancode (0x6E).
    dec.feedScancode(0x2AU);
    dec.feedScancode(0xE0U);
    dec.feedScancode(0x5BU);
    dec.feedScancode(kPs2ScancodeF23);
    dec.feedScancode(0xEEU);
    dec.feedScancode(0xE0U);
    dec.feedScancode(0xDBU);
    dec.feedScancode(0xAAU);
    EXPECT_TRUE(dec.consumeCopilotEvent());
    EXPECT_FALSE(dec.consumeCopilotEvent());
    EXPECT_EQ(dec.copilotCount(), 2ULL);
    EXPECT_FALSE(dec.hasData());

    // Standalone F23 (0x6E) also activates Copilot cleanly.
    dec.feedScancode(kPs2ScancodeF23);
    EXPECT_TRUE(dec.consumeCopilotEvent());
    EXPECT_EQ(dec.copilotCount(), 3ULL);

    // Recorded 10-byte Copilot modifier chord: LCtrl + LShift + LAlt + LSuper.
    const uint8_t hyperPress[] = { 0x1DU, 0x2AU, 0x38U, 0xE0U, 0x5BU };
    const uint8_t hyperBreak[] = { 0x9DU, 0xAAU, 0xB8U, 0xE0U, 0xDBU };
    for (uint8_t sc : hyperPress)
        dec.feedScancode(sc);
    EXPECT_TRUE(dec.consumeCopilotEvent());
    EXPECT_FALSE(dec.consumeCopilotEvent());
    EXPECT_FALSE(dec.hasData());
    EXPECT_EQ(dec.copilotCount(), 4ULL);

    // Auto-repeat while held and redundant F23 do not double-trigger.
    dec.feedScancode(0xE0U);
    dec.feedScancode(0x5BU);
    dec.feedScancode(kPs2ScancodeF23);
    EXPECT_FALSE(dec.consumeCopilotEvent());
    EXPECT_EQ(dec.copilotCount(), 4ULL);

    // Releasing and pressing the chord again triggers a second clean event.
    for (uint8_t sc : hyperBreak)
        dec.feedScancode(sc);
    for (uint8_t sc : hyperPress)
        dec.feedScancode(sc);
    for (uint8_t sc : hyperBreak)
        dec.feedScancode(sc);
    EXPECT_TRUE(dec.consumeCopilotEvent());
    EXPECT_FALSE(dec.hasData());
    EXPECT_EQ(dec.copilotCount(), 5ULL);
}

TEST(Ps2KeyboardTest, PollHardwareDiscardsAuxBytesAndBoundsQueue)
{
    MockPs2Io::clear();
    MockPs2Io::push(kPs2StatusOutputFull, 0x1EU); // stale byte drained by initialize
    Ps2Keyboard<MockPs2Io> kb;
    kb.initialize();
    EXPECT_FALSE(kb.hasData());

    MockPs2Io::push(kPs2StatusOutputFull | kPs2StatusAuxData, 0xAAU); // mouse byte ignored
    MockPs2Io::push(kPs2StatusOutputFull, 0x1EU); // 'a'
    MockPs2Io::push(kPs2StatusOutputFull, kPs2ScancodeF23);
    kb.pollHardware();
    EXPECT_TRUE(kb.hasData());
    EXPECT_TRUE(kb.consumeCopilotEvent());
    char ch = '\0';
    EXPECT_TRUE(kb.tryPop(ch));
    EXPECT_EQ(ch, 'a');
    EXPECT_FALSE(kb.tryPop(ch));
    EXPECT_GE(kb.scancodeCount(), 2ULL);
    EXPECT_EQ(kb.keyCount(), 1ULL);
    EXPECT_EQ(kb.copilotCount(), 1ULL);

    Ps2ScancodeDecoder dec;
    dec.reset();
    for (uint32_t i = 0U; i < kPs2QueueCapacity + 16U; ++i)
        dec.feedScancode(0x1EU);
    EXPECT_EQ(dec.pendingCount(), kPs2QueueCapacity);
}
