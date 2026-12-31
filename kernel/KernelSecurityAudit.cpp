#include "victorios/sys/ForwardSecureAudit.hpp"

#include <stddef.h>
#include <stdint.h>

/// @brief Ring-0 forward-secure `/proc/security` audit telemetry wrapper.
namespace victorios::kernel {

namespace {

/// @brief Singleton Ring-0 ratcheting audit chain state.
/// @return Mutable reference to the kernel audit epoch state.
/// @satisfies VICTORIOS-INTRUSION-002-02
victorios::sys::AuditEpochState& kernelAuditState() noexcept
{
    static victorios::sys::AuditEpochState state {};
    return state;
}

/// @brief Cached latest single-line `/proc/security` denial string.
/// @return Mutable pointer to the 64-byte line buffer.
/// @satisfies VICTORIOS-INTRUSION-002-02
char* lastAuditLine() noexcept
{
    static char line[64] {};
    return line;
}

} // namespace

/// @brief Seal one kernel security event into the forward-secure `BLAKE3` audit chain.
/// @param kind Event category recorded into `/proc/security`.
/// @param subjectId Identifier of the denied or contained entity.
/// @return True when sealed and formatted cleanly.
/// @satisfies VICTORIOS-INTRUSION-002-02
bool recordKernelSecurityEvent(victorios::sys::AuditEventKind kind, uint32_t subjectId) noexcept
{
    uint8_t mac[32] {};
    if (!victorios::sys::appendAuditRecord(kernelAuditState(), kind, subjectId, mac)) {
        return false;
    }
    return victorios::sys::formatBosunDenialLine(kind, subjectId, lastAuditLine(), 64U) > 0U;
}

/// @brief Copy the latest `/proc/security` single-line event record into caller buffer.
/// @param outBuf Destination text buffer.
/// @param outCap Capacity of `outBuf` in bytes.
/// @return Bytes copied excluding null terminator.
/// @satisfies VICTORIOS-INTRUSION-002-02
size_t readProcSecurity(char* outBuf, size_t outCap) noexcept
{
    if ((outBuf == nullptr) || (outCap == 0U)) {
        return 0U;
    }
    const char* src = lastAuditLine();
    size_t n        = 0U;
    while ((src[n] != '\0') && (n + 1U < outCap)) {
        outBuf[n] = src[n];
        ++n;
    }
    outBuf[n] = '\0';
    return n;
}

/// @brief Copy the latest sealed 32-byte chain MAC for authenticated remote audit draining.
/// @param outMac Destination 32-byte digest buffer.
/// @param epochOut Output current audit epoch counter.
/// @return True when copied cleanly.
/// @satisfies VICTORIOS-INTRUSION-002-02
bool drainSealedAuditBatch(uint8_t outMac[32], uint64_t& epochOut) noexcept
{
    if (outMac == nullptr) {
        return false;
    }
    const victorios::sys::AuditEpochState& state = kernelAuditState();
    for (size_t i = 0U; i < 32U; ++i) {
        outMac[i] = state.chainMac[i];
    }
    epochOut = state.epoch;
    return true;
}

} // namespace victorios::kernel
