#pragma once

#include <stddef.h>
#include <stdint.h>

/// @brief Pure batched `poll()` marshalling, readiness translation, and sleep-slice helpers.
namespace victorios::sys {

/// @brief Maximum descriptor entries transmitted in one `PosixOp::PollBatch` request.
/// @satisfies VICTORIOS-CORE-001-01
inline constexpr size_t kMaxPollBatchItems = 64U;

/// @brief Maximum futex sleep slice in kernel ticks (`10 ms` at `100 Hz`) with external hardware sources.
/// @satisfies VICTORIOS-CORE-001-01
inline constexpr uint64_t kExternalPollSliceTicks = 1ULL;

/// @brief Standard `POLLIN` readiness bit.
inline constexpr int16_t kPollBitIn = 0x001;
/// @brief Standard `POLLPRI` readiness bit.
inline constexpr int16_t kPollBitPri = 0x002;
/// @brief Standard `POLLOUT` readiness bit.
inline constexpr int16_t kPollBitOut = 0x004;
/// @brief Standard `POLLERR` readiness bit.
inline constexpr int16_t kPollBitErr = 0x008;
/// @brief Standard `POLLHUP` readiness bit.
inline constexpr int16_t kPollBitHup = 0x010;
/// @brief Standard `POLLNVAL` readiness bit.
inline constexpr int16_t kPollBitNval = 0x020;
/// @brief Standard `POLLRDNORM` readiness bit.
inline constexpr int16_t kPollBitRdNorm = 0x040;
/// @brief Standard `POLLWRNORM` readiness bit.
inline constexpr int16_t kPollBitWrNorm = 0x100;

/// @brief Fixed 8-byte wire descriptor entry packed inside `SharedIpcBuffer::data`.
/// @satisfies VICTORIOS-CORE-001-01
struct PollBatchWireItem {
    /// @brief Target file descriptor number, or negative to ignore.
    int32_t fd { -1 };
    /// @brief Requested event interest bitmask.
    int16_t events { 0 };
    /// @brief Returned readiness event bitmask.
    int16_t revents { 0 };
};

static_assert(sizeof(PollBatchWireItem) == 8U, "PollBatchWireItem must be 8 bytes on the wire");

/// @brief Return true when `count` fits within the single-request poll batch limit.
/// @satisfies VICTORIOS-CORE-001-01
/// @param count Number of `PollBatchWireItem` entries requested.
/// @return True when `count <= kMaxPollBatchItems`.
constexpr bool isValidPollBatchCount(size_t count) noexcept
{
    return count <= kMaxPollBatchItems;
}

/// @brief Translate a wire `pollKind` mask returned by `posix.elf` into `pollfd::revents` bits.
/// @satisfies VICTORIOS-CORE-001-01
/// @param events Caller requested event interest bitmask.
/// @param wirePollKind Server wire readiness encoding (`0x100`, `0x101`, or bitmask).
/// @return Masked `revents` bitmask matching `POSIX.1-2024`.
constexpr int16_t translateWirePollEvents(int16_t events, uint64_t wirePollKind) noexcept
{
    const uint32_t evU = static_cast<uint32_t>(static_cast<uint16_t>(events));
    const uint32_t inM = static_cast<uint32_t>(kPollBitIn) | static_cast<uint32_t>(kPollBitRdNorm);
    const uint32_t ouM = static_cast<uint32_t>(kPollBitOut) | static_cast<uint32_t>(kPollBitWrNorm);
    if (wirePollKind == 0x100ULL) {
        return static_cast<int16_t>(evU & ouM);
    }
    if (wirePollKind == 0x101ULL) {
        return static_cast<int16_t>(evU & (inM | ouM));
    }
    uint32_t rev = 0U;
    if (((wirePollKind & 0x01ULL) != 0ULL) && ((evU & inM) != 0U)) {
        rev |= (evU & inM);
    }
    if (((wirePollKind & 0x04ULL) != 0ULL) && ((evU & ouM) != 0U)) {
        rev |= (evU & ouM);
    }
    if ((wirePollKind & 0x08ULL) != 0ULL) {
        rev |= static_cast<uint32_t>(kPollBitErr);
    }
    if ((wirePollKind & 0x10ULL) != 0ULL) {
        rev |= static_cast<uint32_t>(kPollBitHup);
    }
    return static_cast<int16_t>(rev);
}

/// @brief Compute the bounded futex sleep tick count for one unready `poll()` iteration.
/// @satisfies VICTORIOS-CORE-001-01
/// @param timeoutMs Caller timeout in milliseconds (`-1` for infinite, `0` for non-blocking).
/// @param elapsedTicks Kernel ticks elapsed since `poll()` entry (`100 Hz`).
/// @param hasExternalSource True when any descriptor monitors console, `e1000`, or `vfs.elf` pipes.
/// @return Sleep duration in ticks (`0` to stop immediately, `UINT64_MAX` for infinite sleep).
constexpr uint64_t computePollSleepTicks(int32_t timeoutMs, uint64_t elapsedTicks, bool hasExternalSource) noexcept
{
    if (timeoutMs == 0) {
        return 0ULL;
    }
    if (timeoutMs < 0) {
        return hasExternalSource ? kExternalPollSliceTicks : UINT64_MAX;
    }
    const uint64_t totalTicks = (static_cast<uint64_t>(timeoutMs) + 9ULL) / 10ULL;
    if (elapsedTicks >= totalTicks) {
        return 0ULL;
    }
    const uint64_t rem = totalTicks - elapsedTicks;
    if (hasExternalSource && (rem > kExternalPollSliceTicks)) {
        return kExternalPollSliceTicks;
    }
    return rem;
}

} // namespace victorios::sys
