#pragma once

#include "victorios/hal/PortIo.hpp"

#include <stddef.h>
#include <stdint.h>

namespace victorios::hal {

/// @brief Complementary Metal-Oxide-Semiconductor (CMOS) Real-Time Clock (RTC) index I/O port.
inline constexpr uint16_t kCmosIndexPort = 0x0070U;

/// @brief Complementary Metal-Oxide-Semiconductor (CMOS) Real-Time Clock (RTC) data I/O port.
inline constexpr uint16_t kCmosDataPort = 0x0071U;

/// @brief RTC register index storing current seconds (`0..59`).
inline constexpr uint8_t kRtcRegSeconds = 0x00U;

/// @brief RTC register index storing current minutes (`0..59`).
inline constexpr uint8_t kRtcRegMinutes = 0x02U;

/// @brief RTC register index storing current hours (`0..23` or `1..12` plus Ante/Post Meridiem flag).
inline constexpr uint8_t kRtcRegHours = 0x04U;

/// @brief RTC register index storing weekday (`1..7`, Sunday equals `1`).
inline constexpr uint8_t kRtcRegWeekday = 0x06U;

/// @brief RTC register index storing day of month (`1..31`).
inline constexpr uint8_t kRtcRegDay = 0x07U;

/// @brief RTC register index storing month (`1..12`).
inline constexpr uint8_t kRtcRegMonth = 0x08U;

/// @brief RTC register index storing two-digit year within the century (`0..99`).
inline constexpr uint8_t kRtcRegYear = 0x09U;

/// @brief RTC Status Register A index holding the Update-In-Progress (`UIP`) flag.
inline constexpr uint8_t kRtcRegStatusA = 0x0AU;

/// @brief RTC Status Register B index holding format and update-hold control bits.
inline constexpr uint8_t kRtcRegStatusB = 0x0BU;

/// @brief RTC Status Register D index holding Valid Random-Access Memory (`RAM`) and Time (`VRT`).
inline constexpr uint8_t kRtcRegStatusD = 0x0DU;

/// @brief Advanced Configuration and Power Interface (`ACPI`) CMOS century register index.
inline constexpr uint8_t kRtcRegCentury = 0x32U;

/// @brief Non-Maskable Interrupt (`NMI`) disable bit (bit 7) masked out of CMOS index writes.
inline constexpr uint8_t kCmosIndexMask = 0x7FU;

/// @brief Update-In-Progress (`UIP`) bit inside RTC Status Register A (bit 7).
inline constexpr uint8_t kRtcStatusAUip = 0x80U;

/// @brief 24-hour mode bit inside RTC Status Register B (bit 1).
inline constexpr uint8_t kRtcStatusB24Hour = 0x02U;

/// @brief Pure binary data mode bit inside RTC Status Register B (bit 2; zero denotes Binary-Coded Decimal (`BCD`)).
inline constexpr uint8_t kRtcStatusBBinary = 0x04U;

/// @brief Update-cycle freeze bit inside RTC Status Register B (bit 7).
inline constexpr uint8_t kRtcStatusBSet = 0x80U;

/// @brief Valid RAM and Time (`VRT`) battery-good bit inside RTC Status Register D (bit 7).
inline constexpr uint8_t kRtcStatusDVrt = 0x80U;

/// @brief Post Meridiem (`PM`) bit inside 12-hour RTC hours register readings (bit 7).
inline constexpr uint8_t kRtcHourPmBit = 0x80U;

/// @brief Fixed byte length of formatted International Organisation for Standardisation (`ISO`) 8601 output
/// (`YYYY-MM-DDTHH:MM:SSZ\n`).
inline constexpr size_t kRtcIso8601Length = 21U;

/// @brief Maximum consecutive snapshot retries while avoiding second-rollover tearing.
inline constexpr uint32_t kRtcSnapshotAttempts = 16U;

/// @brief Calendar date and time snapshot exchanged across Ring-3 Inter-Process Communication (`IPC`) and Virtual File
/// System (`VFS`) interfaces.
/// @satisfies VICTORIOS-SRV-DRV-001-02
struct RtcDateTime {
    /// @brief Full four-digit Gregorian year (`1970..9999`).
    uint16_t year { 1970U };
    /// @brief Month of year (`1..12`).
    uint8_t month { 1U };
    /// @brief Day of month (`1..31`).
    uint8_t day { 1U };
    /// @brief Hour of day in 24-hour clock (`0..23`).
    uint8_t hour { 0U };
    /// @brief Minute of hour (`0..59`).
    uint8_t minute { 0U };
    /// @brief Second of minute (`0..59`).
    uint8_t second { 0U };
    /// @brief Day of week (`0 = Sunday .. 6 = Saturday`).
    uint8_t weekday { 4U };
    /// @brief Zero-based day within the year (`0..365`).
    uint16_t yearday { 0U };
    /// @brief Reserved padding keeping struct layout at 12 bytes.
    uint16_t reserved { 0U };
};

static_assert(sizeof(RtcDateTime) == 12U, "RtcDateTime must remain 12 bytes across IPC");

/// @brief Convert a two-digit BCD byte into plain unsigned binary.
/// @param value Packed BCD byte (`0x00..0x99`).
/// @return Decoded integer (`0..99`), or `0xFFU` when either nibble exceeds `9`.
/// @satisfies VICTORIOS-SRV-DRV-001-02
constexpr uint8_t bcdToBinary(uint8_t value) noexcept
{
    const uint8_t high = static_cast<uint8_t>(static_cast<unsigned int>(value) >> 4U);
    const uint8_t low  = static_cast<uint8_t>(value & 0x0FU);
    if ((high > 9U) || (low > 9U))
        return 0xFFU;
    return static_cast<uint8_t>(high * 10U + low);
}

/// @brief Encode an unsigned value (`0..99`) into packed BCD representation.
/// @param value Plain binary value (`0..99`).
/// @return Packed BCD byte, or `0xFFU` when value exceeds `99`.
/// @satisfies VICTORIOS-SRV-DRV-001-02
constexpr uint8_t binaryToBcd(uint8_t value) noexcept
{
    if (value > 99U)
        return 0xFFU;
    return static_cast<uint8_t>(((value / 10U) << 4U) | (value % 10U));
}

/// @brief Determine whether a Gregorian year contains February 29.
/// @param year Full four-digit Gregorian year.
/// @return True when year is a leap year.
/// @satisfies VICTORIOS-SRV-DRV-001-02
constexpr bool isLeapYear(uint16_t year) noexcept
{
    return ((year % 4U == 0U) && (year % 100U != 0U)) || (year % 400U == 0U);
}

/// @brief Return the count of calendar days in a given Gregorian month.
/// @param year Full four-digit Gregorian year.
/// @param month One-based month index (`1..12`).
/// @return Number of days (`28..31`), or zero when month is out of bounds.
/// @satisfies VICTORIOS-SRV-DRV-001-02
constexpr uint8_t daysInMonth(uint16_t year, uint8_t month) noexcept
{
    if ((month < 1U) || (month > 12U))
        return 0U;
    if (month == 2U)
        return static_cast<unsigned char>(isLeapYear(year) ? 29U : 28U);
    constexpr uint8_t kDaysPerMonth[12] = { 31U, 28U, 31U, 30U, 31U, 30U, 31U, 31U, 30U, 31U, 30U, 31U };
    return kDaysPerMonth[month - 1U];
}

/// @brief Validate calendar and clock fields in RtcDateTime.
/// @param dt Date and time record to check.
/// @return True when year (`1970..9999`), month, day, hour, minute, and second lie in range.
/// @satisfies VICTORIOS-SRV-DRV-001-02
constexpr bool isValidDateTime(const RtcDateTime& dt) noexcept
{
    if ((dt.year < 1970U) || (dt.year > 9999U))
        return false;
    const uint8_t maxDay = daysInMonth(dt.year, dt.month);
    if ((maxDay == 0U) || (dt.day < 1U) || (dt.day > maxDay))
        return false;
    if ((dt.hour > 23U) || (dt.minute > 59U) || (dt.second > 59U))
        return false;
    return true;
}

/// @brief Convert a validated Coordinated Universal Time (UTC) RtcDateTime into POSIX epoch seconds.
/// @param dt UTC calendar date and time (`year >= 1970`).
/// @param outEpoch Output seconds since `1970-01-01T00:00:00Z`.
/// @return True when dt holds a valid post-epoch timestamp.
/// @satisfies VICTORIOS-SRV-DRV-001-02
constexpr bool dateTimeToEpochSeconds(const RtcDateTime& dt, int64_t& outEpoch) noexcept
{
    if (!isValidDateTime(dt))
        return false;

    int64_t year        = static_cast<int64_t>(dt.year);
    const int64_t month = static_cast<int64_t>(dt.month);
    const int64_t day   = static_cast<int64_t>(dt.day);
    year -= (month <= 2LL) ? 1LL : 0LL;

    const int64_t era            = (year >= 0LL ? year : year - 399LL) / 400LL;
    const int64_t yoe            = year - era * 400LL;
    const int64_t adjMonth       = month + (month > 2LL ? -3LL : 9LL);
    const int64_t doy            = (153LL * adjMonth + 2LL) / 5LL + day - 1LL;
    const int64_t doe            = yoe * 365LL + yoe / 4LL - yoe / 100LL + doy;
    const int64_t daysSinceEpoch = era * 146097LL + doe - 719468LL;

    outEpoch = daysSinceEpoch * 86400LL + static_cast<int64_t>(dt.hour) * 3600LL
        + static_cast<int64_t>(dt.minute) * 60LL + static_cast<int64_t>(dt.second);
    return true;
}

/// @brief Convert non-negative POSIX epoch seconds into a normalised UTC RtcDateTime.
/// @param epochSec Seconds since `1970-01-01T00:00:00Z`.
/// @param outDt Destination calendar date, time, weekday, and yearday structure.
/// @return True when epochSec converts cleanly into `[1970..9999]`.
/// @satisfies VICTORIOS-SRV-DRV-001-02
constexpr bool epochSecondsToDateTime(int64_t epochSec, RtcDateTime& outDt) noexcept
{
    if (epochSec < 0LL)
        return false;

    const int64_t days   = epochSec / 86400LL;
    const int64_t remSec = epochSec % 86400LL;

    const int64_t shiftedDays = days + 719468LL;
    const int64_t era         = (shiftedDays >= 0LL ? shiftedDays : shiftedDays - 146096LL) / 146097LL;
    const int64_t doe         = shiftedDays - era * 146097LL;
    const int64_t yoe         = (doe - doe / 1460LL + doe / 36524LL - doe / 146096LL) / 365LL;
    const int64_t doy         = doe - (365LL * yoe + yoe / 4LL - yoe / 100LL);
    const int64_t mp          = (5LL * doy + 2LL) / 153LL;
    const int64_t day         = doy - (153LL * mp + 2LL) / 5LL + 1LL;
    const int64_t month       = mp + (mp < 10LL ? 3LL : -9LL);
    const int64_t year        = yoe + era * 400LL + (month <= 2LL ? 1LL : 0LL);

    if ((year < 1970LL) || (year > 9999LL))
        return false;

    uint16_t yday = 0U;
    for (uint8_t m = 1U; m < static_cast<uint8_t>(month); ++m)
        yday = static_cast<uint16_t>(yday + daysInMonth(static_cast<uint16_t>(year), m));
    yday = static_cast<uint16_t>(static_cast<unsigned int>(yday + static_cast<uint16_t>(day)) - 1U);

    outDt.year     = static_cast<uint16_t>(year);
    outDt.month    = static_cast<uint8_t>(month);
    outDt.day      = static_cast<uint8_t>(day);
    outDt.hour     = static_cast<uint8_t>(remSec / 3600LL);
    outDt.minute   = static_cast<uint8_t>((remSec % 3600LL) / 60LL);
    outDt.second   = static_cast<uint8_t>(remSec % 60LL);
    outDt.weekday  = static_cast<uint8_t>((days + 4LL) % 7LL);
    outDt.yearday  = yday;
    outDt.reserved = 0U;
    return true;
}

/// @brief Format an RtcDateTime as `YYYY-MM-DDTHH:MM:SSZ\n` into out.
/// @param dt Valid UTC date and time record.
/// @param out Destination ASCII character buffer.
/// @param cap Byte capacity of out (must hold at least kRtcIso8601Length bytes).
/// @return Byte count `kRtcIso8601Length` written, or zero on invalid input or small buffer.
/// @satisfies VICTORIOS-SRV-DRV-001-02
constexpr size_t formatIso8601(const RtcDateTime& dt, char* out, size_t cap) noexcept
{
    if ((out == nullptr) || (cap < kRtcIso8601Length) || !isValidDateTime(dt))
        return 0U;

    auto writeTwo = [](char* dst, uint16_t val) noexcept {
        dst[0] = static_cast<char>(static_cast<unsigned int>('0') + ((val / 10U) % 10U));
        dst[1] = static_cast<char>(static_cast<unsigned int>('0') + (val % 10U));
    };

    writeTwo(out + 0U, static_cast<uint16_t>(dt.year / 100U));
    writeTwo(out + 2U, static_cast<uint16_t>(dt.year % 100U));
    out[4] = '-';
    writeTwo(out + 5U, dt.month);
    out[7] = '-';
    writeTwo(out + 8U, dt.day);
    out[10] = 'T';
    writeTwo(out + 11U, dt.hour);
    out[13] = ':';
    writeTwo(out + 14U, dt.minute);
    out[16] = ':';
    writeTwo(out + 17U, dt.second);
    out[19] = 'Z';
    out[20] = '\n';
    if (cap > kRtcIso8601Length)
        out[kRtcIso8601Length] = '\0';
    return kRtcIso8601Length;
}

/// @brief Freestanding CMOS RTC driver parameterized on a PortIoDevice transport.
/// @tparam Io Static port I/O transport satisfying PortIoDevice.
/// @satisfies VICTORIOS-SRV-DRV-001-02
template <PortIoDevice Io> class CmosRtc {
public:
    /// @brief Read one CMOS RTC register byte cleanly without disabling NMI.
    /// @param reg Register index in `[0..0x7F]`.
    /// @return Raw register byte returned from kCmosDataPort.
    static uint8_t readRegister(uint8_t reg) noexcept
    {
        Io::writeByte(kCmosIndexPort,
            static_cast<uint8_t>(static_cast<unsigned int>(reg) & static_cast<unsigned int>(kCmosIndexMask)));
        return Io::readByte(kCmosDataPort);
    }

    /// @brief Write one CMOS RTC register byte cleanly without disabling NMI.
    /// @param reg Register index in `[0..0x7F]`.
    /// @param value Byte value written into kCmosDataPort.
    static void writeRegister(uint8_t reg, uint8_t value) noexcept
    {
        Io::writeByte(kCmosIndexPort,
            static_cast<uint8_t>(static_cast<unsigned int>(reg) & static_cast<unsigned int>(kCmosIndexMask)));
        Io::writeByte(kCmosDataPort, value);
    }

    /// @brief Check whether Status Register D reports valid RTC battery power (`VRT`).
    /// @return True when kRtcStatusDVrt is set in kRtcRegStatusD.
    static bool isPowerValid() noexcept
    {
        return (static_cast<unsigned int>(readRegister(kRtcRegStatusD)) & static_cast<unsigned int>(kRtcStatusDVrt))
            != 0U;
    }

    /// @brief Read a tear-free UTC RtcDateTime snapshot after waiting for UIP clear.
    /// @param outDt Output calendar date and time structure.
    /// @param maxPolls Maximum Status Register A reads before failing.
    /// @return True on valid consistent snapshot, or false on timeout or corrupt register data.
    static bool readDateTime(RtcDateTime& outDt, uint32_t maxPolls = 10000U) noexcept
    {
        RawSnapshot curr {};
        if (!captureConsistentSnapshot(maxPolls, curr))
            return false;

        RtcDateTime parsed {};
        if (!decodeSnapshot(curr, parsed))
            return false;

        int64_t epoch = 0LL;
        if (!dateTimeToEpochSeconds(parsed, epoch))
            return false;
        return epochSecondsToDateTime(epoch, outDt);
    }

    /// @brief Read hardware CMOS RTC directly as POSIX UTC epoch seconds.
    /// @param outEpoch Output seconds since `1970-01-01T00:00:00Z`.
    /// @param maxPolls Maximum Status Register A reads before failing.
    /// @return True when the RTC snapshot validates and converts cleanly.
    static bool readEpochSeconds(int64_t& outEpoch, uint32_t maxPolls = 10000U) noexcept
    {
        RtcDateTime dt {};
        if (!readDateTime(dt, maxPolls))
            return false;
        return dateTimeToEpochSeconds(dt, outEpoch);
    }

    /// @brief Program hardware CMOS RTC registers from a validated RtcDateTime using `kRtcStatusBSet`.
    /// @param dt Valid UTC date and time record (`year >= 1970`).
    /// @return True when registers update cleanly, or false on invalid input.
    static bool writeDateTime(const RtcDateTime& dt) noexcept
    {
        int64_t epoch = 0LL;
        if (!dateTimeToEpochSeconds(dt, epoch))
            return false;

        RtcDateTime norm {};
        if (!epochSecondsToDateTime(epoch, norm))
            return false;

        const uint8_t baseStatusB = static_cast<uint8_t>(
            static_cast<unsigned int>(readRegister(kRtcRegStatusB)) & ~static_cast<unsigned int>(kRtcStatusBSet));
        const bool isBinary
            = (static_cast<unsigned int>(baseStatusB) & static_cast<unsigned int>(kRtcStatusBBinary)) != 0U;
        const bool is24Hour
            = (static_cast<unsigned int>(baseStatusB) & static_cast<unsigned int>(kRtcStatusB24Hour)) != 0U;

        writeRegister(kRtcRegStatusB,
            static_cast<uint8_t>(static_cast<unsigned int>(baseStatusB) | static_cast<unsigned int>(kRtcStatusBSet)));

        uint8_t encodedHour = 0U;
        if (is24Hour) {
            encodedHour = encodeField(norm.hour, isBinary);
        } else {
            const bool isPm = norm.hour >= 12U;
            uint8_t h12     = static_cast<uint8_t>(norm.hour % 12U);
            if (h12 == 0U)
                h12 = 12U;
            encodedHour = static_cast<uint8_t>(encodeField(h12, isBinary) | (isPm ? kRtcHourPmBit : 0U));
        }

        writeRegister(kRtcRegSeconds, encodeField(norm.second, isBinary));
        writeRegister(kRtcRegMinutes, encodeField(norm.minute, isBinary));
        writeRegister(kRtcRegHours, encodedHour);
        writeRegister(kRtcRegWeekday, encodeField(static_cast<uint8_t>(norm.weekday + 1U), isBinary));
        writeRegister(kRtcRegDay, encodeField(norm.day, isBinary));
        writeRegister(kRtcRegMonth, encodeField(norm.month, isBinary));
        writeRegister(kRtcRegYear, encodeField(static_cast<uint8_t>(norm.year % 100U), isBinary));
        writeRegister(kRtcRegCentury, encodeField(static_cast<uint8_t>(norm.year / 100U), isBinary));

        writeRegister(kRtcRegStatusB, baseStatusB);
        return true;
    }

    /// @brief Program hardware CMOS RTC registers directly from POSIX UTC epoch seconds.
    /// @param epochSec Non-negative seconds since `1970-01-01T00:00:00Z`.
    /// @return True on valid timestamp write, or false when epochSec is out of bounds.
    static bool writeEpochSeconds(int64_t epochSec) noexcept
    {
        RtcDateTime dt {};
        if (!epochSecondsToDateTime(epochSec, dt))
            return false;
        return writeDateTime(dt);
    }

private:
    /// @brief Raw register sample captured before and after rollover stability checks.
    /// @satisfies VICTORIOS-SRV-DRV-001-06
    struct RawSnapshot {
        /// @brief Raw seconds byte (`0x00`).
        uint8_t second { 0U };
        /// @brief Raw minutes byte (`0x02`).
        uint8_t minute { 0U };
        /// @brief Raw hours byte (`0x04`).
        uint8_t hour { 0U };
        /// @brief Raw day of month byte (`0x07`).
        uint8_t day { 0U };
        /// @brief Raw month byte (`0x08`).
        uint8_t month { 0U };
        /// @brief Raw two-digit year byte (`0x09`).
        uint8_t year { 0U };
        /// @brief Raw century byte (`0x32`).
        uint8_t century { 0U };
        /// @brief Raw Status Register B byte (`0x0B`).
        uint8_t statusB { 0U };

        /// @brief Compare two snapshots for byte-for-byte equality.
        /// @param other Snapshot to compare against.
        /// @return True when all sampled registers match identically.
        constexpr bool operator==(const RawSnapshot& other) const noexcept = default;
    };

    /// @brief Poll Status Register A until UIP clears or maxPolls expires.
    /// @param maxPolls Maximum poll iterations.
    /// @return True when UIP is clear, or false when maxPolls elapses first.
    static bool waitUntilNotUpdating(uint32_t maxPolls) noexcept
    {
        for (uint32_t i = 0U; i < maxPolls; ++i) {
            if ((static_cast<unsigned int>(readRegister(kRtcRegStatusA)) & static_cast<unsigned int>(kRtcStatusAUip))
                == 0U)
                return true;
        }
        return false;
    }

    /// @brief Capture all calendar registers into a RawSnapshot.
    /// @return Populated RawSnapshot value.
    static RawSnapshot captureSnapshot() noexcept
    {
        return RawSnapshot {
            .second  = readRegister(kRtcRegSeconds),
            .minute  = readRegister(kRtcRegMinutes),
            .hour    = readRegister(kRtcRegHours),
            .day     = readRegister(kRtcRegDay),
            .month   = readRegister(kRtcRegMonth),
            .year    = readRegister(kRtcRegYear),
            .century = readRegister(kRtcRegCentury),
            .statusB = readRegister(kRtcRegStatusB),
        };
    }

    /// @brief Capture two consecutive matching RTC register snapshots outside UIP.
    /// @param maxPolls Maximum Status Register A reads per wait.
    /// @param outSnap Receives the tear-free raw register snapshot.
    /// @return True when two consecutive snapshots match cleanly.
    static bool captureConsistentSnapshot(uint32_t maxPolls, RawSnapshot& outSnap) noexcept
    {
        for (uint32_t attempt = 0U; attempt < kRtcSnapshotAttempts; ++attempt) {
            if (!waitUntilNotUpdating(maxPolls))
                return false;
            const RawSnapshot first = captureSnapshot();
            if (!waitUntilNotUpdating(maxPolls))
                return false;
            const RawSnapshot second = captureSnapshot();
            if (first == second) {
                outSnap = first;
                return true;
            }
        }
        return false;
    }

    /// @brief Convert a raw CMOS hour register byte into 24-hour clock format.
    /// @param rawHour Raw hours register byte.
    /// @param isBinary True when Status B selects binary mode.
    /// @param is24Hour True when Status B selects 24-hour mode.
    /// @param outHour Receives the decoded hour (`0..23`).
    /// @return True when the raw hour decodes cleanly.
    static constexpr bool decodeHour(uint8_t rawHour, bool isBinary, bool is24Hour, uint8_t& outHour) noexcept
    {
        const bool isPm = (static_cast<unsigned int>(rawHour) & static_cast<unsigned int>(kRtcHourPmBit)) != 0U;
        const uint8_t masked
            = static_cast<uint8_t>(static_cast<unsigned int>(rawHour) & ~static_cast<unsigned int>(kRtcHourPmBit));
        uint8_t hour = decodeField(is24Hour ? rawHour : masked, isBinary);
        if (hour == 0xFFU)
            return false;
        if (!is24Hour) {
            if ((hour < 1U) || (hour > 12U))
                return false;
            if (!isPm && (hour == 12U))
                hour = 0U;
            else if (isPm && (hour < 12U))
                hour = static_cast<uint8_t>(hour + 12U);
        }
        outHour = hour;
        return true;
    }

    /// @brief Decode a tear-free RawSnapshot into calendar fields in RtcDateTime.
    /// @param snap Captured raw CMOS register snapshot.
    /// @param outDt Receives the decoded calendar fields.
    /// @return True when every register decodes cleanly.
    static constexpr bool decodeSnapshot(const RawSnapshot& snap, RtcDateTime& outDt) noexcept
    {
        const bool isBinary   = (snap.statusB & kRtcStatusBBinary) != 0U;
        const bool is24Hour   = (snap.statusB & kRtcStatusB24Hour) != 0U;
        const uint8_t second  = decodeField(snap.second, isBinary);
        const uint8_t minute  = decodeField(snap.minute, isBinary);
        const uint8_t day     = decodeField(snap.day, isBinary);
        const uint8_t month   = decodeField(snap.month, isBinary);
        const uint8_t yearLow = decodeField(snap.year, isBinary);
        const uint8_t century = decodeField(snap.century, isBinary);
        uint8_t hour          = 0U;
        if ((second == 0xFFU) || (minute == 0xFFU) || (day == 0xFFU) || (month == 0xFFU) || (yearLow == 0xFFU)
            || !decodeHour(snap.hour, isBinary, is24Hour, hour))
            return false;

        const uint16_t fullYear = ((century >= 19U) && (century <= 99U))
            ? static_cast<uint16_t>(static_cast<uint16_t>(century) * 100U + yearLow)
            : static_cast<uint16_t>((yearLow >= 70U ? 1900U : 2000U) + yearLow);

        outDt.year   = fullYear;
        outDt.month  = month;
        outDt.day    = day;
        outDt.hour   = hour;
        outDt.minute = minute;
        outDt.second = second;
        return true;
    }

    /// @brief Decode one CMOS register value according to Status B data format.
    /// @param raw Register byte read from hardware.
    /// @param isBinary True when Status B bit 2 (`BINARY`) equals one.
    /// @return Decoded unsigned integer, or `0xFFU` on invalid BCD digits.
    static constexpr uint8_t decodeField(uint8_t raw, bool isBinary) noexcept
    {
        return isBinary ? raw : bcdToBinary(raw);
    }

    /// @brief Encode one field value into CMOS register format according to Status B.
    /// @param value Plain unsigned integer (`0..99`).
    /// @param isBinary True when Status B bit 2 (`BINARY`) equals one.
    /// @return Encoded byte ready for CMOS write.
    static constexpr uint8_t encodeField(uint8_t value, bool isBinary) noexcept
    {
        return isBinary ? value : binaryToBcd(value);
    }
};

} // namespace victorios::hal
