#include "victorios/hal/CmosRtc.hpp"
#include "victorios/hal/SerialConsole.hpp"
#include "victorios/ipc/ServiceProtocol.hpp"

#include <assert.h>
#include <stdint.h>

extern "C" uint8_t __VERIFIER_nondet_uchar(void);
extern "C" uint16_t __VERIFIER_nondet_ushort(void);

using victorios::hal::bcdToBinary;
using victorios::hal::binaryToBcd;
using victorios::hal::daysInMonth;
using victorios::hal::isLeapYear;
using victorios::hal::RtcDateTime;
using victorios::hal::SerialConsole;
using victorios::ipc::kIpcDataMax;
using victorios::ipc::kIpcPathMax;
using victorios::ipc::SharedIpcBuffer;

struct MockSerialPortIo {
    static inline uint32_t writeCount = 0U;

    static void writeByte(uint16_t, uint8_t) noexcept
    {
        ++writeCount;
    }

    static uint8_t readByte(uint16_t port) noexcept
    {
        // Report LSR transmitter holding register empty (bit 5).
        return (port == 0x3F8U + 5U) ? 0x20U : 0U;
    }
};

int main()
{
    static_assert(sizeof(SharedIpcBuffer) == 8192U);
    static_assert(kIpcPathMax == 256U);
    static_assert(kIpcDataMax == 7936U);
    static_assert(sizeof(RtcDateTime) == 12U);
    static_assert(sizeof(victorios::ipc::PlatformDeviceInfo) == 160U);
    static_assert(sizeof(victorios::ipc::PlatformRasSnapshot) == 128U);

    // 1. BCD <-> binary round-trip and invalid rejection.
    const uint8_t v = __VERIFIER_nondet_uchar();
    if (v <= 99U) {
        const uint8_t bcd = binaryToBcd(v);
        assert(bcd != 0xFFU);
        assert(bcdToBinary(bcd) == v);
    } else {
        assert(binaryToBcd(v) == 0xFFU);
    }

    const uint8_t rawBcd = __VERIFIER_nondet_uchar();
    if ((rawBcd >> 4U) > 9U || (rawBcd & 0x0FU) > 9U)
        assert(bcdToBinary(rawBcd) == 0xFFU);
    else
        assert(bcdToBinary(rawBcd) <= 99U);

    // 2. Calendar bounds for CMOS RTC conversion.
    const uint16_t year = __VERIFIER_nondet_ushort();
    const uint8_t month = __VERIFIER_nondet_uchar();
    if (month == 0U || month > 12U) {
        assert(daysInMonth(year, month) == 0U);
    } else {
        const uint8_t dim = daysInMonth(year, month);
        assert(dim >= 28U && dim <= 31U);
        if (month == 2U)
            assert(dim == (isLeapYear(year) ? 29U : 28U));
    }

    // 3. COM1 serial console initializes and writes bounded output cleanly.
    MockSerialPortIo::writeCount = 0U;
    SerialConsole<MockSerialPortIo> console;
    console.initialize();
    console.writeChar('A');
    assert(MockSerialPortIo::writeCount > 0U);

#ifdef VICTORIOS_BMC_VACUITY_PROBE
#if defined(CPROVER)
    __CPROVER_assert(0, "VANGUARD_VACUITY_PROBE");
#else
    __ESBMC_assert(0, "VANGUARD_VACUITY_PROBE");
#endif
#endif
    return 0;
}
