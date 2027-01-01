#pragma once

#include "victorios/hal/PortIo.hpp"
#include "victorios/types/Freestanding.hpp"

#include <stdint.h>

namespace victorios::hal {

/// @brief Base Input/Output (I/O) port address of Communication Port 1 (COM1) 16550 Universal Asynchronous
/// Receiver/Transmitter (UART).
inline constexpr uint16_t kCom1BasePort = 0x03F8U;

/// @brief UART transmit and receive data register offset when Divisor Latch Access Bit (DLAB) equals zero.
inline constexpr uint16_t kUartRegData = 0U;

/// @brief UART interrupt enable register offset when DLAB equals zero.
inline constexpr uint16_t kUartRegInterruptEnable = 1U;

/// @brief UART First-In First-Out (FIFO) control register offset.
inline constexpr uint16_t kUartRegFifoControl = 2U;

/// @brief UART line control register offset.
inline constexpr uint16_t kUartRegLineControl = 3U;

/// @brief UART modem control register offset.
inline constexpr uint16_t kUartRegModemControl = 4U;

/// @brief UART Line Status Register (LSR) offset.
inline constexpr uint16_t kUartRegLineStatus = 5U;

/// @brief `LSR` bit mask that shows a received byte sits in the receive buffer.
inline constexpr uint8_t kUartLsrDataReady = 0x01U;

/// @brief LSR bit mask that shows the transmitter holding register is empty.
inline constexpr uint8_t kUartLsrTransmitEmpty = 0x20U;

/// @brief Maximum `LSR.THRE` poll iterations before latching a transmit fault.
inline constexpr uint32_t kUartTxPollLimit = 100000U;

/// @brief Parameterized 16550 UART serial console driver that supports host mock testing.
/// @tparam Io Port I/O backend that satisfies PortIoDevice.
/// @satisfies VICTORIOS-SRV-DRV-001-03
template <PortIoDevice Io> class SerialConsole {
public:
    /// @brief Construct a SerialConsole bound to a UART base I/O port.
    /// @param basePort Base port address; defaults to kCom1BasePort.
    explicit constexpr SerialConsole(uint16_t basePort = kCom1BasePort) noexcept
        : m_basePort(basePort)
    {
    }

    /// @brief Initialise the 16550 UART to 115200 baud, 8N1, with FIFO active.
    void initialize() const noexcept
    {
        Io::writeByte(static_cast<uint16_t>(m_basePort + kUartRegInterruptEnable), 0x00U);
        Io::writeByte(static_cast<uint16_t>(m_basePort + kUartRegLineControl), 0x80U);
        Io::writeByte(static_cast<uint16_t>(m_basePort + kUartRegData), 0x01U);
        Io::writeByte(static_cast<uint16_t>(m_basePort + kUartRegInterruptEnable), 0x00U);
        Io::writeByte(static_cast<uint16_t>(m_basePort + kUartRegLineControl), 0x03U);
        Io::writeByte(static_cast<uint16_t>(m_basePort + kUartRegFifoControl), 0xC7U);
        Io::writeByte(static_cast<uint16_t>(m_basePort + kUartRegModemControl), 0x0BU);
    }

    /// @brief Transmit an American Standard Code for Information Interchange (ASCII) character and translate '\n' to
    /// "\r\n".
    /// @param ch ASCII character to transmit.
    void writeChar(char ch) const noexcept
    {
        if (ch == '\n')
            writeRawByte('\r');
        writeRawByte(static_cast<uint8_t>(ch));
    }

    /// @brief Transmit a StringView sequentially over the serial port.
    /// @param text Character sequence to transmit.
    void writeString(victorios::types::StringView text) const noexcept
    {
        for (char ch : text)
            writeChar(ch);
    }

    /// @brief Format and transmit a 64-bit unsigned integer as "0x" with 16 hexadecimal digits.
    /// @param value Unsigned integer to transmit in hexadecimal.
    void writeHex(uint64_t value) const noexcept
    {
        static constexpr char kHexDigits[] = "0123456789abcdef";
        writeString("0x");
        for (int shift = 60; shift >= 0; shift -= 4) {
            const uint8_t nibble = static_cast<uint8_t>((value >> static_cast<unsigned int>(shift)) & 0xFU);
            writeRawByte(static_cast<uint8_t>(kHexDigits[nibble]));
        }
    }

    /// @brief Read one queued ASCII byte from UART without blocking when idle.
    /// @param outChar Output character receiving the read byte when available.
    /// @return True when a byte was ready and stored in outChar.
    bool tryReadChar(char& outChar) const noexcept
    {
        const uint16_t lsrPort = static_cast<uint16_t>(m_basePort + kUartRegLineStatus);
        if ((Io::readByte(lsrPort) & kUartLsrDataReady) == 0U)
            return false;
        const uint8_t raw = Io::readByte(static_cast<uint16_t>(m_basePort + kUartRegData));
        outChar           = (raw == '\r') ? '\n' : static_cast<char>(raw);
        return true;
    }

    /// @brief Return true when a prior transmit poll timed out and latched a fault.
    /// @return True while the UART transmitter is marked faulted.
    bool hasTxFault() const noexcept
    {
        return m_txFaulted;
    }

    /// @brief Clear the latched transmit fault flag to retry polling.
    void clearTxFault() const noexcept
    {
        m_txFaulted = false;
    }

private:
    /// @brief Poll the UART LSR with a static bound, then transmit one raw byte.
    /// @param byte Raw byte value to write to the UART data register.
    void writeRawByte(uint8_t byte) const noexcept
    {
        const uint16_t lsrPort = static_cast<uint16_t>(m_basePort + kUartRegLineStatus);
        if (m_txFaulted) {
            if ((Io::readByte(lsrPort) & kUartLsrTransmitEmpty) == 0U) {
                return;
            }
            m_txFaulted = false;
        } else {
            uint32_t spins = 0U;
            while ((Io::readByte(lsrPort) & kUartLsrTransmitEmpty) == 0U) {
                ++spins;
                if (spins >= kUartTxPollLimit) {
                    m_txFaulted = true;
                    return;
                }
            }
        }
        Io::writeByte(static_cast<uint16_t>(m_basePort + kUartRegData), byte);
    }

    /// @brief Base I/O port address for the UART device.
    uint16_t m_basePort;
    /// @brief Sticky fault flag latched when `LSR.THRE` polling times out.
    mutable bool m_txFaulted { false };
};

} // namespace victorios::hal
