#pragma once

#include "victorios/hal/InputEvent.hpp"
#include "victorios/types/Freestanding.hpp"

#include <stddef.h>
#include <stdint.h>

namespace victorios::hal {

/// @brief Standard `USB` `HID` boot interface class code.
/// @satisfies VICTORIOS-HAL-PCIE-001-06
inline constexpr uint8_t kUsbClassHid = 0x03U;

/// @brief Standard `USB` `HID` boot interface subclass code.
/// @satisfies VICTORIOS-HAL-PCIE-001-06
inline constexpr uint8_t kUsbSubclassBoot = 0x01U;

/// @brief Standard `USB` `HID` boot keyboard protocol code.
/// @satisfies VICTORIOS-HAL-PCIE-001-06
inline constexpr uint8_t kUsbProtocolKeyboard = 0x01U;

/// @brief Standard `USB` `HID` boot mouse protocol code.
/// @satisfies VICTORIOS-HAL-PCIE-001-06
inline constexpr uint8_t kUsbProtocolMouse = 0x02U;

/// @brief Maximum descriptors parsed from one `USB` configuration descriptor blob.
/// @satisfies VICTORIOS-HAL-PCIE-001-06
inline constexpr size_t kUsbMaxConfigDescriptors = 64U;

/// @brief Packed 8-byte `USB` control-transfer setup packet (`Appendix B`).
/// @satisfies VICTORIOS-HAL-PCIE-001-06
struct [[gnu::packed]] UsbSetupPacket {
    /// @brief Request direction, type, and recipient bitmap.
    uint8_t bmRequestType { 0U };
    /// @brief Standard or class-specific request opcode.
    uint8_t bRequest { 0U };
    /// @brief Request-specific 16-bit value field.
    uint16_t wValue { 0U };
    /// @brief Request-specific 16-bit index field.
    uint16_t wIndex { 0U };
    /// @brief Data stage length in bytes.
    uint16_t wLength { 0U };
};

static_assert(sizeof(UsbSetupPacket) == 8U, "UsbSetupPacket must be exactly 8 bytes");

/// @brief Discovered `USB` Boot-`HID` interrupt `IN` endpoint metadata.
/// @satisfies VICTORIOS-HAL-PCIE-001-06
struct UsbBootHidEndpoint {
    /// @brief Owning `USB` interface number.
    uint8_t interfaceNum { 0U };
    /// @brief Endpoint address including direction bit (`0x80`).
    uint8_t endpointAddr { 0U };
    /// @brief Polling interval encoded by the endpoint descriptor.
    uint8_t interval { 0U };
    /// @brief Non-zero when a matching Boot-`HID` interrupt `IN` endpoint was found.
    uint8_t valid { 0U };
    /// @brief Maximum interrupt packet payload size in bytes.
    uint16_t maxPacketSize { 0U };
};

/// @brief Build a `USB` `GET_DESCRIPTOR` setup packet.
/// @param descType Descriptor type (`1` device, `2` configuration).
/// @param descIndex Zero-based descriptor index.
/// @param length Requested transfer length in bytes.
/// @return Encoded 8-byte setup packet.
/// @satisfies VICTORIOS-HAL-PCIE-001-06
constexpr UsbSetupPacket makeGetDescriptorPacket(uint8_t descType, uint8_t descIndex, uint16_t length) noexcept
{
    const uint32_t value = (static_cast<uint32_t>(descType) << 8U) | static_cast<uint32_t>(descIndex);
    return UsbSetupPacket { 0x80U, 0x06U, static_cast<uint16_t>(value), 0U, length };
}

/// @brief Build a `USB` `SET_ADDRESS` setup packet.
/// @param address Target device address (`1..127`).
/// @return Encoded 8-byte setup packet.
/// @satisfies VICTORIOS-HAL-PCIE-001-06
constexpr UsbSetupPacket makeSetAddressPacket(uint8_t address) noexcept
{
    return UsbSetupPacket { 0x00U, 0x05U, static_cast<uint16_t>(address & 0x7FU), 0U, 0U };
}

/// @brief Build a `USB` `SET_CONFIGURATION` setup packet.
/// @param configValue Configuration value selected from the descriptor.
/// @return Encoded 8-byte setup packet.
/// @satisfies VICTORIOS-HAL-PCIE-001-08
constexpr UsbSetupPacket makeSetConfigPacket(uint8_t configValue) noexcept
{
    return UsbSetupPacket { 0x00U, 0x09U, static_cast<uint16_t>(configValue), 0U, 0U };
}

/// @brief Build a `HID` `SET_PROTOCOL` setup packet selecting Boot (`0`) or Report (`1`) mode.
/// @param interfaceNum Target `HID` interface number.
/// @param bootProtocol True for Boot protocol (`0`), false for Report protocol (`1`).
/// @return Encoded 8-byte setup packet.
/// @satisfies VICTORIOS-HAL-PCIE-001-08
constexpr UsbSetupPacket makeHidSetProtocolPacket(uint8_t interfaceNum, bool bootProtocol) noexcept
{
    return UsbSetupPacket { 0x21U, 0x0BU, static_cast<uint16_t>(bootProtocol ? 0U : 1U),
        static_cast<uint16_t>(interfaceNum), 0U };
}

/// @brief Build a `HID` `SET_IDLE` setup packet disabling redundant idle reports.
/// @param interfaceNum Target `HID` interface number.
/// @param duration Idle duration in 4 ms units (`0` for indefinite).
/// @return Encoded 8-byte setup packet.
/// @satisfies VICTORIOS-HAL-PCIE-001-08
constexpr UsbSetupPacket makeHidSetIdlePacket(uint8_t interfaceNum, uint8_t duration) noexcept
{
    const uint32_t value = static_cast<uint32_t>(duration) << 8U;
    return UsbSetupPacket { 0x21U, 0x0AU, static_cast<uint16_t>(value), static_cast<uint16_t>(interfaceNum), 0U };
}

/// @brief Update active `HID` boot interface protocol from a descriptor slice.
/// @param desc Interface descriptor bytes (`descLen >= 9`).
/// @param activeIface Updated with the interface number.
/// @param activeProto Updated with boot protocol (`1` or `2`), or `0` otherwise.
/// @satisfies VICTORIOS-HAL-PCIE-001-08
constexpr void updateActiveHidInterface(const uint8_t* desc, uint8_t& activeIface, uint8_t& activeProto) noexcept
{
    activeIface       = desc[2U];
    const uint8_t cls = desc[5U];
    const uint8_t sub = desc[6U];
    const uint8_t prt = desc[7U];
    const bool isBoot = (cls == kUsbClassHid) && (sub == kUsbSubclassBoot);
    activeProto
        = static_cast<uint8_t>((isBoot && ((prt == kUsbProtocolKeyboard) || (prt == kUsbProtocolMouse))) ? prt : 0U);
}

/// @brief Capture a Boot-`HID` interrupt `IN` endpoint into the matching output slot.
/// @param desc Endpoint descriptor bytes (`descLen >= 7`).
/// @param activeIface Owning interface number.
/// @param activeProto Active boot protocol (`1` keyboard, `2` mouse).
/// @param outKbd Keyboard endpoint slot updated when empty.
/// @param outMouse Mouse endpoint slot updated when empty.
/// @satisfies VICTORIOS-HAL-PCIE-001-08
constexpr void captureBootHidEndpoint(const uint8_t* desc, uint8_t activeIface, uint8_t activeProto,
    UsbBootHidEndpoint& outKbd, UsbBootHidEndpoint& outMouse) noexcept
{
    const uint8_t addr = desc[2U];
    const uint8_t attr = desc[3U];
    if (((static_cast<uint32_t>(addr) & 0x80U) == 0U) || ((static_cast<uint32_t>(addr) & 0x0FU) == 0U)
        || ((static_cast<uint32_t>(attr) & 0x03U) != 0x03U)) {
        return;
    }
    const uint32_t mpsRaw = (static_cast<uint32_t>(desc[4U]) | (static_cast<uint32_t>(desc[5U]) << 8U)) & 0x07FFU;
    if (mpsRaw == 0U)
        return;
    const UsbBootHidEndpoint ep { activeIface, addr, desc[6U], 1U, static_cast<uint16_t>(mpsRaw) };
    if ((activeProto == kUsbProtocolKeyboard) && (outKbd.valid == 0U))
        outKbd = ep;
    else if ((activeProto == kUsbProtocolMouse) && (outMouse.valid == 0U))
        outMouse = ep;
    else {
        // Preserve the first endpoint discovered for each role.
    }
}

/// @brief Mutable cursor state used while parsing a `USB` configuration descriptor blob.
/// @satisfies VICTORIOS-HAL-PCIE-001-08
struct UsbHidParseState {
    /// @brief Current byte offset within the configuration descriptor buffer.
    size_t offset { 0U };
    /// @brief Most recently seen interface number.
    uint8_t activeIface { 0U };
    /// @brief Active Boot-`HID` protocol (`1` keyboard, `2` mouse, or `0`).
    uint8_t activeProto { 0U };
};

/// @brief Parse one `USB` descriptor entry and advance the parse cursor.
/// @param configBytes Contiguous configuration descriptor bytes.
/// @param state Mutable cursor and active interface state.
/// @param outKbd Keyboard endpoint slot updated when empty.
/// @param outMouse Mouse endpoint slot updated when empty.
/// @return True when the descriptor entry was valid and consumed.
/// @satisfies VICTORIOS-HAL-PCIE-001-08
constexpr bool stepUsbHidDescriptor(victorios::types::Span<const uint8_t> configBytes, UsbHidParseState& state,
    UsbBootHidEndpoint& outKbd, UsbBootHidEndpoint& outMouse) noexcept
{
    const size_t remaining = configBytes.size() - state.offset;
    if (remaining < 2U)
        return false;
    const uint8_t descLen  = configBytes[state.offset];
    const uint8_t descType = configBytes[state.offset + 1U];
    if ((descLen < 2U) || (descLen > remaining))
        return false;
    if ((descType == 0x04U) && (descLen >= 9U))
        updateActiveHidInterface(configBytes.data() + state.offset, state.activeIface, state.activeProto);
    else if ((descType == 0x05U) && (descLen >= 7U) && (state.activeProto != 0U))
        captureBootHidEndpoint(
            configBytes.data() + state.offset, state.activeIface, state.activeProto, outKbd, outMouse);
    else {
        // Skip unrelated descriptors cleanly.
    }
    state.offset += descLen;
    return true;
}

/// @brief Parse a `USB` configuration descriptor blob for Boot-`HID` keyboard and mouse endpoints.
/// @param configBytes Contiguous configuration descriptor bytes.
/// @param outKbd Keyboard endpoint slot that receives the first discovered match.
/// @param outMouse Mouse endpoint slot that receives the first discovered match.
/// @return True when at least one Boot-`HID` endpoint was discovered without malformed lengths.
/// @satisfies VICTORIOS-HAL-PCIE-001-08
constexpr bool parseUsbBootHidConfig(victorios::types::Span<const uint8_t> configBytes, UsbBootHidEndpoint& outKbd,
    UsbBootHidEndpoint& outMouse) noexcept
{
    outKbd   = UsbBootHidEndpoint {};
    outMouse = UsbBootHidEndpoint {};
    if (configBytes.size() < 9U)
        return false;
    if ((configBytes[0U] < 9U) || (configBytes[1U] != 0x02U))
        return false;
    const uint16_t wTotal = static_cast<uint16_t>(
        static_cast<uint32_t>(configBytes[2U]) | (static_cast<uint32_t>(configBytes[3U]) << 8U));
    if (wTotal < 9U)
        return false;
    const size_t clampedLen
        = (static_cast<size_t>(wTotal) < configBytes.size()) ? static_cast<size_t>(wTotal) : configBytes.size();
    const victorios::types::Span<const uint8_t> bounded(configBytes.data(), clampedLen);

    UsbHidParseState state {};
    for (size_t step = 0U; (step < kUsbMaxConfigDescriptors) && (state.offset < bounded.size()); ++step) {
        if (!stepUsbHidDescriptor(bounded, state, outKbd, outMouse))
            return false;
    }
    return (outKbd.valid != 0U) || (outMouse.valid != 0U);
}

/// @brief Translate a special non-letter `USB` `HID` usage code to Set 1 scancode and ASCII.
/// @param usage `HID` keyboard usage identifier.
/// @param outScancode Receives Set 1 scancode on match.
/// @return Control or whitespace ASCII character, or zero when non-ASCII.
/// @satisfies VICTORIOS-HAL-PCIE-001-07
constexpr char mapSpecialUsbUsage(uint8_t usage, uint16_t& outScancode) noexcept
{
    switch (usage) {
    case 0x28U:
        outScancode = 0x1CU;
        return '\n';
    case 0x29U:
        outScancode = 0x01U;
        return 0x1B;
    case 0x2AU:
        outScancode = 0x0EU;
        return '\b';
    case 0x2BU:
        outScancode = 0x0FU;
        return '\t';
    case 0x2CU:
        outScancode = 0x39U;
        return ' ';
    case 0x4FU:
        outScancode = static_cast<uint16_t>(kKeyExtendedBit | 0x4DU);
        return '\0';
    case 0x50U:
        outScancode = static_cast<uint16_t>(kKeyExtendedBit | 0x4BU);
        return '\0';
    case 0x51U:
        outScancode = static_cast<uint16_t>(kKeyExtendedBit | 0x50U);
        return '\0';
    case 0x52U:
        outScancode = static_cast<uint16_t>(kKeyExtendedBit | 0x48U);
        return '\0';
    default:
        return '\0';
    }
}

/// @brief Translate a UK `ISO` punctuation `USB` `HID` usage code to Set 1 scancode and ASCII.
/// @param usage `HID` keyboard usage identifier.
/// @param shiftActive True when either Shift modifier is held.
/// @param outScancode Receives Set 1 scancode on match.
/// @return Mapped ASCII character, or zero when unmatched.
/// @satisfies VICTORIOS-HAL-PCIE-001-07
constexpr char mapPunctuationUsbUsage(uint8_t usage, bool shiftActive, uint16_t& outScancode) noexcept
{
    struct PunctEntry {
        uint8_t usage;
        uint8_t scancode;
        char normal;
        char shifted;
    };
    static constexpr PunctEntry kTable[13] = {
        { 0x2DU, 0x0CU, '-', '_' },
        { 0x2EU, 0x0DU, '=', '+' },
        { 0x2FU, 0x1AU, '[', '{' },
        { 0x30U, 0x1BU, ']', '}' },
        { 0x31U, 0x2BU, '\\', '|' },
        { 0x32U, 0x2BU, '#', '~' },
        { 0x33U, 0x27U, ';', ':' },
        { 0x34U, 0x28U, '\'', '@' },
        { 0x35U, 0x29U, '`', '~' },
        { 0x36U, 0x33U, ',', '<' },
        { 0x37U, 0x34U, '.', '>' },
        { 0x38U, 0x35U, '/', '?' },
        { 0x64U, 0x56U, '\\', '|' },
    };
    for (const PunctEntry& entry : kTable) {
        if (entry.usage == usage) {
            outScancode = entry.scancode;
            return shiftActive ? entry.shifted : entry.normal;
        }
    }
    return '\0';
}

/// @brief Translate one `USB` `HID` usage code to a Set 1 scancode and optional ASCII byte.
/// @param usage `HID` keyboard usage identifier (`0x00..0xFF`).
/// @param shiftActive True when either Shift modifier is depressed.
/// @param outScancode Receives Set 1 scancode (with `kKeyExtendedBit` for arrows).
/// @return Printable or control ASCII character, or zero when non-ASCII.
/// @satisfies VICTORIOS-HAL-PCIE-001-07
constexpr char mapUsbUsageToSet1(uint8_t usage, bool shiftActive, uint16_t& outScancode) noexcept
{
    static constexpr uint8_t kLetterScancodes[26]
        = { 0x1EU, 0x30U, 0x2EU, 0x20U, 0x12U, 0x21U, 0x22U, 0x23U, 0x17U, 0x24U, 0x25U, 0x26U, 0x32U, 0x31U, 0x18U,
              0x19U, 0x10U, 0x13U, 0x1FU, 0x14U, 0x16U, 0x2FU, 0x11U, 0x2DU, 0x15U, 0x2CU };
    static constexpr char kDigitChars[10] = { '1', '2', '3', '4', '5', '6', '7', '8', '9', '0' };
    static constexpr char kDigitShift[10] = { '!', '"', '#', '$', '%', '^', '&', '*', '(', ')' };
    outScancode                           = 0U;
    if ((usage >= 0x04U) && (usage <= 0x1DU)) {
        const size_t idx = static_cast<size_t>(usage - 0x04U);
        outScancode      = kLetterScancodes[idx];
        return static_cast<char>(static_cast<unsigned int>(shiftActive ? 'A' : 'a') + idx);
    }
    if ((usage >= 0x1EU) && (usage <= 0x27U)) {
        const size_t idx = static_cast<size_t>(usage - 0x1EU);
        outScancode      = static_cast<uint16_t>(0x02U + idx);
        return shiftActive ? kDigitShift[idx] : kDigitChars[idx];
    }
    const char punct = mapPunctuationUsbUsage(usage, shiftActive, outScancode);
    if (punct != '\0')
        return punct;
    return mapSpecialUsbUsage(usage, outScancode);
}

/// @brief Stateful decoder turning 8-byte `USB` Boot keyboard reports into `InputEvent` records.
/// @satisfies VICTORIOS-HAL-PCIE-001-07
class UsbBootKeyboardTracker final {
public:
    /// @brief Construct an empty Boot keyboard state tracker.
    constexpr UsbBootKeyboardTracker() noexcept = default;

    /// @brief Clear latched modifier bits, active key slots, and diagnostics trigger state.
    // misra-cpp23-exempt: MISRA-M23-019 (constexpr-cpp23) - mutates tracker state
    constexpr void reset() noexcept
    {
        m_prevMods    = 0U;
        m_guiTapArmed = false;
        m_diagPending = false;
        for (size_t i = 0U; i < 6U; ++i)
            m_prevKeys[i] = 0U;
    }

    /// @brief Return and clear a pending Mac `Cmd` tap or Copilot `F23` diagnostics event.
    /// @return True once per detected standalone `GUI`/`Cmd` tap or `F23` press.
    // misra-cpp23-exempt: MISRA-M23-019 (constexpr-cpp23) - clears latched event flag
    constexpr bool consumeDiagEvent() noexcept
    {
        const bool pending = m_diagPending;
        m_diagPending      = false;
        return pending;
    }

    /// @brief Decode one 8-byte Boot keyboard report and emit press/release events.
    /// @param report Pointer to an 8-byte `HID` Boot keyboard report.
    /// @param reportLen Byte length of `report` (must be `>= 8`).
    /// @param timestampTicks Monotonic tick timestamp assigned to emitted events.
    /// @param queue Destination raw input-event ring buffer.
    /// @param outAscii Optional 7-byte buffer that receives newly pressed ASCII bytes (can be null).
    /// @return Number of `InputEvent` records pushed into `queue`.
    // misra-cpp23-exempt: MISRA-M23-019 (constexpr-cpp23) - mutates tracker state
    constexpr size_t decodeReport(const uint8_t* report, size_t reportLen, uint64_t timestampTicks,
        InputEventQueue& queue, char* outAscii = nullptr) noexcept
    {
        if ((report == nullptr) || (reportLen < 8U))
            return 0U;
        for (size_t i = 0U; i < 6U; ++i) {
            if (report[2U + i] == 0x01U) // ErrorRollOver: ignore entire report without releasing held keys.
                return 0U;
        }
        size_t pushed    = emitModifierDiff(report[0], timestampTicks, queue);
        const bool shift = (static_cast<uint32_t>(report[0]) & 0x22U) != 0U;
        pushed += emitReleasedKeys(report + 2U, shift, timestampTicks, queue);
        pushed += emitPressedKeys(report + 2U, report[0], timestampTicks, queue, outAscii);
        updateDiagTrigger(report[0], report + 2U);
        m_prevMods = report[0];
        for (size_t i = 0U; i < 6U; ++i)
            m_prevKeys[i] = report[2U + i];
        return pushed;
    }

private:
    /// @brief Fold a lowercase ASCII letter into its control code when Control is held.
    /// @param ch Candidate ASCII character.
    /// @param ctrl True when either Control modifier is held.
    /// @return Control character in `[1..26]`, or `ch` unchanged.
    static constexpr char applyCtrlModifier(char ch, bool ctrl) noexcept
    {
        if ((ch != '\0') && ctrl && (ch >= 'a') && (ch <= 'z'))
            return static_cast<char>(static_cast<unsigned int>(ch - 'a') + 1U);
        return ch;
    }

    /// @brief Emit release events for keys present in `m_prevKeys` but absent from `curKeys`.
    /// @param curKeys Six current key usage bytes.
    /// @param shift True when Shift is held.
    /// @param timestampTicks Event timestamp ticks.
    /// @param queue Destination event queue.
    /// @return Number of emitted release events.
    constexpr size_t emitReleasedKeys(
        const uint8_t* curKeys, bool shift, uint64_t timestampTicks, InputEventQueue& queue) const noexcept
    {
        size_t pushed = 0U;
        for (size_t i = 0U; i < 6U; ++i) {
            const uint8_t prev = m_prevKeys[i];
            if ((prev == 0U) || containsUsage(curKeys, prev))
                continue;
            uint16_t sc = 0U;
            mapUsbUsageToSet1(prev, shift, sc);
            if (sc != 0U) {
                queue.push(InputEvent { timestampTicks, static_cast<uint16_t>(InputEventType::Key), sc, kKeyRelease });
                ++pushed;
            }
        }
        return pushed;
    }

    /// @brief Emit press events and optional ASCII bytes for newly pressed keys.
    /// @param curKeys Six current key usage bytes.
    /// @param mods Current report modifier bitmap.
    /// @param timestampTicks Event timestamp ticks.
    /// @param queue Destination event queue.
    /// @param outAscii Optional 7-byte ASCII output buffer.
    /// @return Number of emitted press events.
    constexpr size_t emitPressedKeys(const uint8_t* curKeys, uint8_t mods, uint64_t timestampTicks,
        InputEventQueue& queue, char* outAscii) const noexcept
    {
        const bool shift = (static_cast<uint32_t>(mods) & 0x22U) != 0U;
        const bool ctrl  = (static_cast<uint32_t>(mods) & 0x11U) != 0U;
        size_t pushed    = 0U;
        size_t asciiPos  = 0U;
        for (size_t i = 0U; i < 6U; ++i) {
            const uint8_t cur = curKeys[i];
            if ((cur == 0U) || containsUsage(m_prevKeys, cur))
                continue;
            uint16_t sc = 0U;
            char ch     = applyCtrlModifier(mapUsbUsageToSet1(cur, shift, sc), ctrl);
            if (sc != 0U) {
                queue.push(InputEvent { timestampTicks, static_cast<uint16_t>(InputEventType::Key), sc, kKeyPress });
                ++pushed;
            }
            if ((outAscii != nullptr) && (ch != '\0') && (asciiPos < 6U))
                outAscii[asciiPos++] = ch;
        }
        if (outAscii != nullptr)
            outAscii[asciiPos] = '\0';
        return pushed;
    }
    /// @brief Test whether `usage` appears in a 6-byte Boot keyboard usage array.
    /// @param keys Pointer to six key usage bytes.
    /// @param usage Target usage identifier.
    /// @return True when present.
    static constexpr bool containsUsage(const uint8_t* keys, uint8_t usage) noexcept
    {
        for (size_t i = 0U; i < 6U; ++i) {
            if (keys[i] == usage)
                return true;
        }
        return false;
    }

    /// @brief Update standalone Mac `Cmd` tap and Copilot `F23` diagnostics trigger state.
    /// @param newMods Current report modifier bitmap.
    /// @param curKeys Six current key usage bytes.
    // misra-cpp23-exempt: MISRA-M23-019 (constexpr-cpp23) - updates trigger latch state
    constexpr void updateDiagTrigger(uint8_t newMods, const uint8_t* curKeys) noexcept
    {
        if (containsUsage(curKeys, 0x72U) && !containsUsage(m_prevKeys, 0x72U)) {
            m_diagPending = true;
            m_guiTapArmed = false;
            return;
        }
        bool anyKey = false;
        for (size_t i = 0U; i < 6U; ++i)
            anyKey = anyKey || (curKeys[i] != 0U);
        const bool prevGui = (static_cast<uint32_t>(m_prevMods) & 0x88U) != 0U;
        const bool curGui  = (static_cast<uint32_t>(newMods) & 0x88U) != 0U;
        if (!curGui) {
            m_diagPending = m_diagPending || (prevGui && m_guiTapArmed);
            m_guiTapArmed = false;
        } else if (anyKey) {
            m_guiTapArmed = false;
        } else if (!prevGui) {
            m_guiTapArmed = true;
        } else {
            // Retain armed state while only GUI modifier remains held.
        }
    }

    /// @brief Emit press or release events for changed modifier keys (`Ctrl`, `Shift`, `Alt`, `GUI`).
    /// @param newMods Current report modifier bitmap.
    /// @param timestampTicks Event timestamp ticks.
    /// @param queue Destination event queue.
    /// @return Number of events emitted.
    constexpr size_t emitModifierDiff(uint8_t newMods, uint64_t timestampTicks, InputEventQueue& queue) const noexcept
    {
        static constexpr uint8_t kModMasks[8]  = { 0x01U, 0x02U, 0x04U, 0x08U, 0x10U, 0x20U, 0x40U, 0x80U };
        static constexpr uint16_t kModScans[8] = {
            0x1DU,
            0x2AU,
            0x38U,
            static_cast<uint16_t>(kKeyExtendedBit | 0x5BU),
            0x9DU,
            0x36U,
            0xB8U,
            static_cast<uint16_t>(kKeyExtendedBit | 0x5CU),
        };
        const uint32_t changed = static_cast<uint32_t>(m_prevMods) ^ static_cast<uint32_t>(newMods);
        size_t pushed          = 0U;
        for (size_t i = 0U; i < 8U; ++i) {
            const uint32_t mask = static_cast<uint32_t>(kModMasks[i]);
            if ((changed & mask) != 0U) {
                const int32_t val = ((static_cast<uint32_t>(newMods) & mask) != 0U) ? kKeyPress : kKeyRelease;
                queue.push(
                    InputEvent { timestampTicks, static_cast<uint16_t>(InputEventType::Key), kModScans[i], val });
                ++pushed;
            }
        }
        return pushed;
    }

    /// @brief Previous report modifier bitmap.
    uint8_t m_prevMods { 0U };
    /// @brief Previous report six-key rollover array.
    uint8_t m_prevKeys[6] {};
    /// @brief True while a standalone `GUI`/`Cmd` modifier tap awaits clean release.
    bool m_guiTapArmed { false };
    /// @brief True when a `Cmd` tap or Copilot `F23` press queued a diagnostics toggle.
    bool m_diagPending { false };
};

/// @brief Stateful decoder turning 3- or 4-byte `USB` Boot mouse reports into `InputEvent` records.
/// @satisfies VICTORIOS-HAL-PCIE-001-07
class UsbBootMouseDecoder final {
public:
    /// @brief Construct an empty Boot mouse decoder.
    constexpr UsbBootMouseDecoder() noexcept = default;

    /// @brief Clear latched pointer button state.
    // misra-cpp23-exempt: MISRA-M23-019 (constexpr-cpp23) - mutates decoder state
    constexpr void reset() noexcept
    {
        m_prevButtons = 0U;
    }

    /// @brief Decode one 3- or 4-byte `USB` Boot mouse report into `InputEvent` records.
    /// @param report Pointer to Boot mouse report bytes (`buttons`, `dx`, `dy`, optional `wheel`).
    /// @param reportLen Byte length of `report` (must be `>= 3`).
    /// @param timestampTicks Monotonic tick timestamp assigned to emitted events.
    /// @param queue Destination raw input-event ring buffer.
    /// @return Number of `InputEvent` records pushed into `queue`.
    // misra-cpp23-exempt: MISRA-M23-019 (constexpr-cpp23) - mutates decoder state
    constexpr size_t decodeReport(
        const uint8_t* report, size_t reportLen, uint64_t timestampTicks, InputEventQueue& queue) noexcept
    {
        static constexpr uint16_t kBtnCodes[3] = { kBtnLeft, kBtnRight, kBtnMiddle };
        if ((report == nullptr) || (reportLen < 3U))
            return 0U;
        size_t pushed          = 0U;
        const uint32_t buttons = static_cast<uint32_t>(report[0]) & 0x07U;
        const uint32_t diff    = static_cast<uint32_t>(m_prevButtons) ^ buttons;
        for (size_t i = 0U; i < 3U; ++i) {
            const uint32_t bit = 1U << static_cast<uint32_t>(i);
            if ((diff & bit) != 0U) {
                const int32_t val = ((buttons & bit) != 0U) ? kKeyPress : kKeyRelease;
                queue.push(
                    InputEvent { timestampTicks, static_cast<uint16_t>(InputEventType::Key), kBtnCodes[i], val });
                ++pushed;
            }
        }
        m_prevButtons    = static_cast<uint8_t>(buttons);
        const int32_t dx = static_cast<int32_t>(static_cast<int8_t>(report[1]));
        const int32_t dy = static_cast<int32_t>(static_cast<int8_t>(report[2]));
        if (dx != 0) {
            queue.push(InputEvent { timestampTicks, static_cast<uint16_t>(InputEventType::Rel), kRelX, dx });
            ++pushed;
        }
        if (dy != 0) {
            queue.push(InputEvent { timestampTicks, static_cast<uint16_t>(InputEventType::Rel), kRelY, dy });
            ++pushed;
        }
        if (reportLen >= 4U) {
            const int32_t wheel = static_cast<int32_t>(static_cast<int8_t>(report[3]));
            if (wheel != 0) {
                queue.push(InputEvent { timestampTicks, static_cast<uint16_t>(InputEventType::Rel), kRelWheel, wheel });
                ++pushed;
            }
        }
        if (pushed != 0U) {
            queue.push(InputEvent { timestampTicks, static_cast<uint16_t>(InputEventType::Syn), 0U, 0 });
            ++pushed;
        }
        return pushed;
    }

private:
    /// @brief Latched three-bit pointer button state from the previous report.
    uint8_t m_prevButtons { 0U };
};

} // namespace victorios::hal
