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

} // namespace
