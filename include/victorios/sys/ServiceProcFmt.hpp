#pragma once

#include "victorios/ipc/SvcProtocol.hpp"
#include "victorios/sys/ForwardSecureAudit.hpp"
#include "victorios/sys/ProcFs.hpp"
#include "victorios/sys/ServiceSupervisor.hpp"

#include <stddef.h>
#include <stdint.h>

/// @brief Read-only `/proc/services` text formatter and `ForwardSecureAudit` lifecycle event helper.
namespace victorios::sys {

/// @brief Service lifecycle audit sub-event codes sealed into `ForwardSecureAudit`.
/// @satisfies VICTORIOS-SVC-003-02
enum class ServiceAuditEvent : uint8_t {
    /// @brief New immutable generation committed atomically.
    GenerationCommitted = 1U,
    /// @brief Active generation rolled back after critical failure or operator request.
    GenerationRolledBack = 2U,
    /// @brief Service spawned or entered starting state.
    ServiceStarted = 3U,
    /// @brief Service signalled readiness.
    ServiceReady = 4U,
    /// @brief Service cut over to its warm standby replica.
    StandbyCutover = 5U,
    /// @brief Service latched into `Failed` after exhausting its restart budget.
    ServiceFailed = 6U,
    /// @brief Service manager initiated graceful reverse-topological shutdown.
    ManagerShutdown = 7U
};

/// @brief Freestanding formatter for `/proc/services` snapshots and forward-secure lifecycle records.
/// @satisfies VICTORIOS-SVC-003-02
class ServiceProcFmt {
public:
    /// @brief Pack live `ServiceSupervisor` state into a wire `SvcTelemetrySnapshot`.
    /// @param sup Active service supervisor instance.
    /// @param out Destination wire snapshot.
    /// @satisfies VICTORIOS-SVC-003-02
    static void populateSnapshot(const ServiceSupervisor& sup, victorios::ipc::SvcTelemetrySnapshot& out) noexcept
    {
        out                = victorios::ipc::SvcTelemetrySnapshot {};
        out.rollbackCount  = sup.rollbackCount();
        out.emergencyShell = static_cast<uint8_t>(sup.emergencyShellRequired() ? 1U : 0U);
        if (!sup.hasActiveGeneration()) {
            return;
        }
        const ServiceGenerationSnapshot& snap = sup.activeSnapshot();
        const size_t cappedCount              = (snap.serviceCount <= victorios::ipc::kSvcWireMaxServices)
            ? snap.serviceCount
            : victorios::ipc::kSvcWireMaxServices;
        out.generationId                      = snap.generationId;
        out.serviceCount                      = static_cast<uint32_t>(cappedCount);
        out.knownGood                         = static_cast<uint8_t>(snap.knownGood ? 1U : 0U);
        for (size_t i = 0U; i < 32U; ++i) {
            out.generationDigest[i] = snap.digest[i];
        }
        for (size_t i = 0U; i < out.serviceCount; ++i) {
            const GenerationServiceEntry& ent = snap.entries[i];
            const ServiceRuntimeSlot& slot    = sup.slotAt(i);
            victorios::ipc::SvcStatusRow& row = out.rows[i];
            for (size_t k = 0U; k < victorios::ipc::kSvcWireNameLen; ++k) {
                row.name[k] = ent.name[k];
            }
            row.state       = static_cast<uint8_t>(slot.state);
            row.tier        = static_cast<uint8_t>(ent.tier);
            row.criticality = static_cast<uint8_t>(ent.criticality);
            row.restarts    = slot.restartCount;
            row.primaryPid  = slot.primaryPid;
            row.standbyPid  = slot.standbyPid;
        }
    }

    /// @brief Render `/proc/services` text summary from `snap` into `out`.
    /// @param snap Wire telemetry snapshot returned by `svc.elf`.
    /// @param out Destination character buffer.
    /// @param cap Capacity of `out` in bytes.
    /// @return Formatted byte length excluding null terminator.
    /// @satisfies VICTORIOS-SVC-003-02
    static size_t formatServicesTable(const victorios::ipc::SvcTelemetrySnapshot& snap, char* out, size_t cap) noexcept
    {
        if ((out == nullptr) || (cap == 0U)) {
            return 0U;
        }
        size_t pos = 0U;
        ProcFs::appendText(out, cap, pos, "Generation:     ");
        ProcFs::appendU64(out, cap, pos, snap.generationId);
        ProcFs::appendText(out, cap, pos, "\nKnownGood:      ");
        ProcFs::appendU64(out, cap, pos, snap.knownGood);
        ProcFs::appendText(out, cap, pos, "\nRollbacks:      ");
        ProcFs::appendU64(out, cap, pos, snap.rollbackCount);
        ProcFs::appendText(out, cap, pos, "\nEmergencyShell: ");
        ProcFs::appendU64(out, cap, pos, snap.emergencyShell);
        ProcFs::appendText(out, cap, pos, "\nDigestPrefix:   ");
        appendHexPrefix(out, cap, pos, snap.generationDigest, 8U);
        ProcFs::appendText(out, cap, pos, "\nServices:       ");
        const size_t count = (snap.serviceCount <= victorios::ipc::kSvcWireMaxServices)
            ? static_cast<size_t>(snap.serviceCount)
            : victorios::ipc::kSvcWireMaxServices;
        ProcFs::appendU64(out, cap, pos, count);
        ProcFs::appendText(out, cap, pos, "\n");
        for (size_t i = 0U; i < count; ++i) {
            appendServiceRow(out, cap, pos, snap.rows[i]);
        }
        return pos;
    }

    /// @brief Seal one service lifecycle event into the ratcheting `BLAKE3` audit chain.
    /// @param audit Mutable forward-secure audit epoch state.
    /// @param serviceIdx Affected service index or generation identifier (`0..0xFFFFFF`).
    /// @param eventCode Lifecycle event sub-category.
    /// @param outMac Output 32-byte sealed chain MAC.
    /// @return True when sealed and epoch key ratcheted cleanly.
    /// @satisfies VICTORIOS-SVC-003-02
    static bool sealLifecycleAudit(
        AuditEpochState& audit, uint32_t serviceIdx, ServiceAuditEvent eventCode, uint8_t outMac[32]) noexcept
    {
        const uint32_t subject = ((serviceIdx & 0xFFFFFFU) << 8U) | static_cast<uint32_t>(eventCode);
        return appendAuditRecord(audit, AuditEventKind::ServiceLifecycle, subject, outMac);
    }

private:
    /// @brief Append lowercase hex digits for the first `byteCount` bytes of `digest`.
    /// @param out Destination buffer. @param cap Capacity. @param pos Write cursor. @param digest Bytes. @param
    /// byteCount Count.
    static void appendHexPrefix(char* out, size_t cap, size_t& pos, const uint8_t* digest, size_t byteCount) noexcept
    {
        static constexpr char kHex[] = "0123456789abcdef";
        for (size_t i = 0U; (i < byteCount) && ((pos + 2U) < cap); ++i) {
            out[pos++] = kHex[(static_cast<unsigned int>(digest[i]) >> 4U) & 0xFU];
            out[pos++] = kHex[static_cast<unsigned int>(digest[i]) & 0xFU];
        }
        if (pos < cap) {
            out[pos] = '\0';
        }
    }

    /// @brief Return short ASCII label for a `ManagedServiceState` numeric code.
    /// @param code Encoded state byte. @return Null-terminated state label.
    static constexpr const char* stateLabel(uint8_t code) noexcept
    {
        static constexpr const char* kStates[7]
            = { "stopped", "starting", "ready", "restarting", "draining", "failover", "failed" };
        return (code < 7U) ? kStates[code] : "unknown";
    }

    /// @brief Return short ASCII label for a `ServiceTier` numeric code.
    /// @param code Encoded tier byte. @return Null-terminated tier label.
    static constexpr const char* tierLabel(uint8_t code) noexcept
    {
        static constexpr const char* kTiers[4] = { "oneshot", "supervised", "standby", "voted" };
        return (code < 4U) ? kTiers[code] : "unknown";
    }

    /// @brief Append one formatted service status line into `out`.
    /// @param out Destination buffer. @param cap Capacity. @param pos Cursor. @param row Status row.
    static void appendServiceRow(char* out, size_t cap, size_t& pos, const victorios::ipc::SvcStatusRow& row) noexcept
    {
        char safeName[victorios::ipc::kSvcWireNameLen] {};
        for (size_t i = 0U; (i + 1U) < victorios::ipc::kSvcWireNameLen; ++i) {
            safeName[i] = row.name[i];
            if (safeName[i] == '\0') {
                break;
            }
        }
        ProcFs::appendText(out, cap, pos, "svc=");
        ProcFs::appendText(out, cap, pos, safeName[0] != '\0' ? safeName : "unnamed");
        ProcFs::appendText(out, cap, pos, " state=");
        ProcFs::appendText(out, cap, pos, stateLabel(row.state));
        ProcFs::appendText(out, cap, pos, " tier=");
        ProcFs::appendText(out, cap, pos, tierLabel(row.tier));
        ProcFs::appendText(out, cap, pos, " pid=");
        ProcFs::appendU64(out, cap, pos, row.primaryPid);
        ProcFs::appendText(out, cap, pos, " standby=");
        ProcFs::appendU64(out, cap, pos, row.standbyPid);
        ProcFs::appendText(out, cap, pos, " restarts=");
        ProcFs::appendU64(out, cap, pos, row.restarts);
        ProcFs::appendText(out, cap, pos, "\n");
    }
};

} // namespace victorios::sys
