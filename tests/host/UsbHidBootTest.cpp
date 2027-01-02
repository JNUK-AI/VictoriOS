#include "victorios/hal/UsbHidBoot.hpp"

#include <gtest/gtest.h>

namespace {

using namespace victorios::hal;

TEST(UsbHidBootTest, BuildsStandardAndHidControlSetupPackets)
{
    const UsbSetupPacket getDesc = makeGetDescriptorPacket(2U, 0U, 64U);
    EXPECT_EQ(getDesc.bmRequestType, 0x80U);
    EXPECT_EQ(getDesc.bRequest, 0x06U);
    EXPECT_EQ(getDesc.wValue, 0x0200U);
    EXPECT_EQ(getDesc.wLength, 64U);

    const UsbSetupPacket setAddr = makeSetAddressPacket(5U);
    EXPECT_EQ(setAddr.bRequest, 0x05U);
    EXPECT_EQ(setAddr.wValue, 5U);

    const UsbSetupPacket setCfg = makeSetConfigPacket(1U);
    EXPECT_EQ(setCfg.bRequest, 0x09U);
    EXPECT_EQ(setCfg.wValue, 1U);

    const UsbSetupPacket setProto = makeHidSetProtocolPacket(2U, true);
    EXPECT_EQ(setProto.bmRequestType, 0x21U);
    EXPECT_EQ(setProto.bRequest, 0x0BU);
    EXPECT_EQ(setProto.wValue, 0U);
    EXPECT_EQ(setProto.wIndex, 2U);

    const UsbSetupPacket setIdle = makeHidSetIdlePacket(2U, 0U);
    EXPECT_EQ(setIdle.bmRequestType, 0x21U);
    EXPECT_EQ(setIdle.bRequest, 0x0AU);
    EXPECT_EQ(setIdle.wIndex, 2U);
}

TEST(UsbHidBootTest, ParsesBootHidConfigAndRejectsMalformedDescriptors)
{
    const uint8_t cfg[] = {
        9U,
        0x02U,
        41U,
        0U,
        2U,
        1U,
        0U,
        0xA0U,
        50U,
        // Interface 0: HID Boot Keyboard
        9U,
        0x04U,
        0U,
        0U,
        1U,
        kUsbClassHid,
        kUsbSubclassBoot,
        kUsbProtocolKeyboard,
        0U,
        7U,
        0x05U,
        0x81U,
        0x03U,
        8U,
        0U,
        10U,
        // Interface 1: HID Boot Mouse
        9U,
        0x04U,
        1U,
        0U,
        1U,
        kUsbClassHid,
        kUsbSubclassBoot,
        kUsbProtocolMouse,
        0U,
        7U,
        0x05U,
        0x82U,
        0x03U,
        4U,
        0U,
        10U,
    };

    UsbBootHidEndpoint kbd {};
    UsbBootHidEndpoint mouse {};
    ASSERT_TRUE(parseUsbBootHidConfig(victorios::types::Span<const uint8_t>(cfg, sizeof(cfg)), kbd, mouse));
    EXPECT_EQ(kbd.valid, 1U);
    EXPECT_EQ(kbd.interfaceNum, 0U);
    EXPECT_EQ(kbd.endpointAddr, 0x81U);
    EXPECT_EQ(kbd.maxPacketSize, 8U);
    EXPECT_EQ(mouse.valid, 1U);
    EXPECT_EQ(mouse.interfaceNum, 1U);
    EXPECT_EQ(mouse.endpointAddr, 0x82U);
    EXPECT_EQ(mouse.maxPacketSize, 4U);

    // Truncated descriptor must fail closed.
    const uint8_t badShort[] = { 9U, 0x02U, 9U, 0U };
    EXPECT_FALSE(parseUsbBootHidConfig(victorios::types::Span<const uint8_t>(badShort, sizeof(badShort)), kbd, mouse));

    // Zero-length descriptor must fail closed without hanging.
    const uint8_t badZero[] = { 0U, 0x02U, 0U, 0U, 0U, 0U, 0U, 0U, 0U };
    EXPECT_FALSE(parseUsbBootHidConfig(victorios::types::Span<const uint8_t>(badZero, sizeof(badZero)), kbd, mouse));
}

TEST(UsbHidBootTest, DecodesKeyboardAndMouseBootReports)
{
    InputEventQueue q;
    UsbBootKeyboardTracker kbd;
    kbd.reset();
    char ascii[8] {};
    // Shift + 'a' (0x04) + Enter (0x28)
    const uint8_t down[8] = { 0x02U, 0U, 0x04U, 0x28U, 0U, 0U, 0U, 0U };
    EXPECT_GE(kbd.decodeReport(down, sizeof(down), 10ULL, q, ascii), 3U);
    EXPECT_STREQ(ascii, "A\n");
    EXPECT_EQ(kbd.decodeReport(down, 4U, 11ULL, q, ascii), 0U);

    // Release all keys.
    const uint8_t up[8] = { 0U, 0U, 0U, 0U, 0U, 0U, 0U, 0U };
    EXPECT_GE(kbd.decodeReport(up, sizeof(up), 12ULL, q, ascii), 3U);

    InputEvent ev {};
    ASSERT_TRUE(q.tryPop(ev));
    EXPECT_EQ(ev.type, static_cast<uint16_t>(InputEventType::Key));
    EXPECT_EQ(ev.value, kKeyPress);

    // Ctrl + 'c' maps to 0x03.
    const uint8_t ctrlC[8] = { 0x01U, 0U, 0x06U, 0U, 0U, 0U, 0U, 0U };
    EXPECT_GE(kbd.decodeReport(ctrlC, sizeof(ctrlC), 13ULL, q, ascii), 2U);
    EXPECT_EQ(ascii[0], 0x03);

    // Mouse left button + movement + wheel.
    q.reset();
    UsbBootMouseDecoder mouse;
    mouse.reset();
    const uint8_t mrep[4] = { 0x01U, 0x0AU, 0xFBU, 0x01U };
    EXPECT_EQ(mouse.decodeReport(mrep, sizeof(mrep), 20ULL, q), 5U);
    EXPECT_EQ(mouse.decodeReport(mrep, 2U, 21ULL, q), 0U);

    ASSERT_TRUE(q.tryPop(ev));
    EXPECT_EQ(ev.code, kBtnLeft);
    EXPECT_EQ(ev.value, kKeyPress);
    ASSERT_TRUE(q.tryPop(ev));
    EXPECT_EQ(ev.code, kRelX);
    EXPECT_EQ(ev.value, 10);
    ASSERT_TRUE(q.tryPop(ev));
    EXPECT_EQ(ev.code, kRelY);
    EXPECT_EQ(ev.value, -5);
    ASSERT_TRUE(q.tryPop(ev));
    EXPECT_EQ(ev.code, kRelWheel);
    EXPECT_EQ(ev.value, 1);
    ASSERT_TRUE(q.tryPop(ev));
    EXPECT_EQ(ev.type, static_cast<uint16_t>(InputEventType::Syn));
}

TEST(UsbHidBootTest, MapsUkIsoPunctuationAndDigits)
{
    uint16_t sc = 0U;
    EXPECT_EQ(mapUsbUsageToSet1(0x1FU, true, sc), '"');
    EXPECT_EQ(sc, 0x03U);
    EXPECT_EQ(mapUsbUsageToSet1(0x2DU, false, sc), '-');
    EXPECT_EQ(mapUsbUsageToSet1(0x2DU, true, sc), '_');
    EXPECT_EQ(mapUsbUsageToSet1(0x2EU, false, sc), '=');
    EXPECT_EQ(mapUsbUsageToSet1(0x2EU, true, sc), '+');
    EXPECT_EQ(mapUsbUsageToSet1(0x2FU, false, sc), '[');
    EXPECT_EQ(mapUsbUsageToSet1(0x2FU, true, sc), '{');
    EXPECT_EQ(mapUsbUsageToSet1(0x30U, false, sc), ']');
    EXPECT_EQ(mapUsbUsageToSet1(0x30U, true, sc), '}');
    EXPECT_EQ(mapUsbUsageToSet1(0x31U, false, sc), '\\');
    EXPECT_EQ(mapUsbUsageToSet1(0x31U, true, sc), '|');
    EXPECT_EQ(mapUsbUsageToSet1(0x32U, false, sc), '#');
    EXPECT_EQ(mapUsbUsageToSet1(0x32U, true, sc), '~');
    EXPECT_EQ(mapUsbUsageToSet1(0x33U, false, sc), ';');
    EXPECT_EQ(mapUsbUsageToSet1(0x33U, true, sc), ':');
    EXPECT_EQ(mapUsbUsageToSet1(0x34U, false, sc), '\'');
    EXPECT_EQ(mapUsbUsageToSet1(0x34U, true, sc), '@');
    EXPECT_EQ(mapUsbUsageToSet1(0x35U, false, sc), '`');
    EXPECT_EQ(mapUsbUsageToSet1(0x36U, false, sc), ',');
    EXPECT_EQ(mapUsbUsageToSet1(0x36U, true, sc), '<');
    EXPECT_EQ(mapUsbUsageToSet1(0x37U, false, sc), '.');
    EXPECT_EQ(mapUsbUsageToSet1(0x37U, true, sc), '>');
    EXPECT_EQ(mapUsbUsageToSet1(0x38U, false, sc), '/');
    EXPECT_EQ(mapUsbUsageToSet1(0x38U, true, sc), '?');
    EXPECT_EQ(mapUsbUsageToSet1(0x64U, false, sc), '\\');
    EXPECT_EQ(mapUsbUsageToSet1(0x64U, true, sc), '|');
}

TEST(UsbHidBootTest, DetectsStandaloneCmdTapAndCopilotF23DiagTriggers)
{
    InputEventQueue q;
    UsbBootKeyboardTracker kbd;
    kbd.reset();
    char ascii[8] {};

    // Left Cmd (0x08) press then clean release triggers consumeDiagEvent() once.
    const uint8_t lCmdDown[8] = { 0x08U, 0U, 0U, 0U, 0U, 0U, 0U, 0U };
    const uint8_t allUp[8]    = { 0U, 0U, 0U, 0U, 0U, 0U, 0U, 0U };
    ASSERT_EQ(kbd.decodeReport(lCmdDown, sizeof(lCmdDown), 1ULL, q, ascii), 1U);
    EXPECT_FALSE(kbd.consumeDiagEvent());
    // Still held without keys keeps armed state.
    EXPECT_EQ(kbd.decodeReport(lCmdDown, sizeof(lCmdDown), 2ULL, q, ascii), 0U);
    ASSERT_EQ(kbd.decodeReport(allUp, sizeof(allUp), 3ULL, q, ascii), 1U);
    EXPECT_TRUE(kbd.consumeDiagEvent());
    EXPECT_FALSE(kbd.consumeDiagEvent());

    InputEvent ev {};
    ASSERT_TRUE(q.tryPop(ev));
    EXPECT_EQ(ev.code, static_cast<uint16_t>(kKeyExtendedBit | 0x5BU));
    EXPECT_EQ(ev.value, kKeyPress);
    ASSERT_TRUE(q.tryPop(ev));
    EXPECT_EQ(ev.code, static_cast<uint16_t>(kKeyExtendedBit | 0x5BU));
    EXPECT_EQ(ev.value, kKeyRelease);

    // Right Cmd (0x80) tap emits 0x5C and triggers diag event.
    const uint8_t rCmdDown[8] = { 0x80U, 0U, 0U, 0U, 0U, 0U, 0U, 0U };
    ASSERT_EQ(kbd.decodeReport(rCmdDown, sizeof(rCmdDown), 4ULL, q, ascii), 1U);
    ASSERT_EQ(kbd.decodeReport(allUp, sizeof(allUp), 5ULL, q, ascii), 1U);
    EXPECT_TRUE(kbd.consumeDiagEvent());
    ASSERT_TRUE(q.tryPop(ev));
    EXPECT_EQ(ev.code, static_cast<uint16_t>(kKeyExtendedBit | 0x5CU));

    // Cmd + 'c' chord must NOT trigger diag event.
    const uint8_t cmdC[8] = { 0x08U, 0U, 0x06U, 0U, 0U, 0U, 0U, 0U };
    kbd.decodeReport(lCmdDown, sizeof(lCmdDown), 6ULL, q, ascii);
    kbd.decodeReport(cmdC, sizeof(cmdC), 7ULL, q, ascii);
    kbd.decodeReport(allUp, sizeof(allUp), 8ULL, q, ascii);
    EXPECT_FALSE(kbd.consumeDiagEvent());

    // Windows Copilot F23 (0x72) press triggers diag event immediately.
    const uint8_t f23Down[8] = { 0U, 0U, 0x72U, 0U, 0U, 0U, 0U, 0U };
    kbd.decodeReport(f23Down, sizeof(f23Down), 9ULL, q, ascii);
    EXPECT_TRUE(kbd.consumeDiagEvent());
    kbd.decodeReport(allUp, sizeof(allUp), 10ULL, q, ascii);
    EXPECT_FALSE(kbd.consumeDiagEvent());
}

TEST(UsbHidBootTest, ParsesCompositeLogitechStyleConfigDescriptor)
{
    const uint8_t cfg[] = {
        9U,
        0x02U,
        84U,
        0U,
        3U,
        1U,
        0U,
        0xA0U,
        50U,
        // Interface 0: HID Boot Keyboard + HID descriptor + EP 0x81
        9U,
        0x04U,
        0U,
        0U,
        1U,
        kUsbClassHid,
        kUsbSubclassBoot,
        kUsbProtocolKeyboard,
        0U,
        9U,
        0x21U,
        0x11U,
        0x01U,
        0U,
        1U,
        0x22U,
        59U,
        0U,
        7U,
        0x05U,
        0x81U,
        0x03U,
        8U,
        0U,
        2U,
        // Interface 1: HID Boot Mouse + HID descriptor + EP 0x82
        9U,
        0x04U,
        1U,
        0U,
        1U,
        kUsbClassHid,
        kUsbSubclassBoot,
        kUsbProtocolMouse,
        0U,
        9U,
        0x21U,
        0x11U,
        0x01U,
        0U,
        1U,
        0x22U,
        148U,
        0U,
        7U,
        0x05U,
        0x82U,
        0x03U,
        8U,
        0U,
        2U,
        // Interface 2: Vendor HID++ + HID descriptor + EP 0x83
        9U,
        0x04U,
        2U,
        0U,
        1U,
        kUsbClassHid,
        0x00U,
        0x00U,
        0U,
        9U,
        0x21U,
        0x11U,
        0x01U,
        0U,
        1U,
        0x22U,
        98U,
        0U,
        7U,
        0x05U,
        0x83U,
        0x03U,
        20U,
        0U,
        2U,
    };
    static_assert(sizeof(cfg) == 84U, "Composite config descriptor length mismatch");
    UsbBootHidEndpoint kbd {};
    UsbBootHidEndpoint mouse {};
    ASSERT_TRUE(parseUsbBootHidConfig(victorios::types::Span<const uint8_t>(cfg, sizeof(cfg)), kbd, mouse));
    EXPECT_EQ(kbd.valid, 1U);
    EXPECT_EQ(kbd.interfaceNum, 0U);
    EXPECT_EQ(kbd.endpointAddr, 0x81U);
    EXPECT_EQ(mouse.valid, 1U);
    EXPECT_EQ(mouse.interfaceNum, 1U);
    EXPECT_EQ(mouse.endpointAddr, 0x82U);
}

} // namespace
