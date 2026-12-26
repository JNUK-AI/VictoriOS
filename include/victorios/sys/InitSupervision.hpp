#pragma once

#include <stddef.h>
#include <stdint.h>

namespace victorios::sys {

/// @brief Maximum core Ring-3 services supervised by `init.elf`.
inline constexpr size_t kMaxSupervisedServices = 8U;

/// @brief Base restart backoff interval in scheduler timer ticks.
inline constexpr uint64_t kServiceBaseBackoffTicks = 10ULL;

/// @brief Maximum exponential shift applied to service restart backoff.
inline constexpr uint32_t kServiceMaxBackoffShift = 4U;

/// @brief Lifecycle state of a Ring-3 service managed by `InitSupervisor`.
/// @satisfies VICTORIOS-SEC-DISP-001-02
enum class ServiceState : uint8_t {
    /// @brief Service stopped cleanly or has not started yet.
    Stopped = 0U,
    /// @brief Service is currently active under a valid thread identifier.
    Running = 1U,
    /// @brief Service exited abnormally and awaits backoff restart.
    Restarting = 2U,
    /// @brief Service exhausted its restart budget and stays stopped.
    Failed = 3U
};

/// @brief Metadata record tracking one supervised Ring-3 service slot.
/// @satisfies VICTORIOS-SEC-DISP-001-02
struct SupervisedService {
    /// @brief Logical service identifier assigned by `init.elf`.
    uint32_t serviceId { 0U };
    /// @brief Capability slot referencing the service endpoint.
    uint32_t capSlot { 0U };
    /// @brief Active thread identifier while running, or zero otherwise.
    uint64_t tid { 0ULL };
    /// @brief Number of abnormal restarts consumed so far.
    uint32_t restartCount { 0U };
    /// @brief Maximum abnormal restarts permitted before entering `Failed`.
    uint32_t maxRestarts { 0U };
    /// @brief Earliest timer tick allowing the next restart attempt.
    uint64_t nextRestartTick { 0ULL };
    /// @brief Exit status recorded from the latest service termination.
    int64_t lastExitCode { 0LL };
    /// @brief Current lifecycle state of this service.
    ServiceState state { ServiceState::Stopped };
    /// @brief True when this table slot holds a registered service.
    bool used { false };
};

/// @brief Bounded capability-based restart supervisor for core Ring-3 servers.
/// @satisfies VICTORIOS-SEC-DISP-001-02
class InitSupervisor {
public:
    /// @brief Construct an empty supervisor with zero registered services.
    constexpr InitSupervisor() noexcept = default;

    /// @brief Register a Ring-3 service with a bounded abnormal-restart budget.
    /// @satisfies `VICTORIOS-SEC-DISP-001-02`
    /// @param serviceId Unique non-zero logical service identifier.
    /// @param capSlot Endpoint capability slot delegated to the service.
    /// @param maxRestarts Maximum abnormal restarts allowed before latching `Failed`.
    /// @return True when the service was registered without colliding or overflowing.
    // misra-cpp23-exempt: MISRA-M23-019 (constexpr-cpp23) - mutates state via member call, reference, or local pointer
    constexpr bool registerService(uint32_t serviceId, uint32_t capSlot, uint32_t maxRestarts) noexcept
    {
        if (serviceId == 0U)
            return false;
        size_t freeIdx = kMaxSupervisedServices;
        for (size_t i = 0U; i < kMaxSupervisedServices; ++i) {
            if (m_services[i].used) {
                if (m_services[i].serviceId == serviceId)
                    return false;
            } else if (freeIdx == kMaxSupervisedServices) {
                freeIdx = i;
            }
            // else: intentionally unhandled
        }
        if (freeIdx == kMaxSupervisedServices)
            return false;
        SupervisedService& slot = m_services[freeIdx];
        slot.serviceId          = serviceId;
        slot.capSlot            = capSlot;
        slot.tid                = 0ULL;
        slot.restartCount       = 0U;
        slot.maxRestarts        = maxRestarts;
        slot.nextRestartTick    = 0ULL;
        slot.lastExitCode       = 0LL;
        slot.state              = ServiceState::Stopped;
        slot.used               = true;
        return true;
    }

    /// @brief Record that a registered service started executing under `tid`.
    /// @satisfies `VICTORIOS-SEC-DISP-001-02`
    /// @param serviceId Registered service identifier.
    /// @param tid Non-zero thread identifier assigned to the running instance.
    /// @return True when the service transitioned to `Running`.
    constexpr bool markStarted(uint32_t serviceId, uint64_t tid) noexcept
    {
        SupervisedService* svc = findMutable(serviceId);
        if ((svc == nullptr) || (tid == 0ULL) || (svc->state == ServiceState::Failed))
            return false;
        svc->tid   = tid;
        svc->state = ServiceState::Running;
        return true;
    }

    /// @brief Record service termination and compute whether a bounded restart occurs.
    /// @satisfies `VICTORIOS-SEC-DISP-001-02`
    /// @param serviceId Registered service identifier.
    /// @param exitCode Process exit status (`0` means clean stop).
    /// @param nowTick Current scheduler timer tick.
    /// @param outShouldRestart Output flag set true when a restart is scheduled.
    /// @param outNextTick Output earliest tick permitted for restart.
    /// @return True when `serviceId` exists and state updated cleanly.
    constexpr bool recordExit(
        uint32_t serviceId, int64_t exitCode, uint64_t nowTick, bool& outShouldRestart, uint64_t& outNextTick) noexcept
    {
        outShouldRestart       = false;
        outNextTick            = 0ULL;
        SupervisedService* svc = findMutable(serviceId);
        if (svc == nullptr)
            return false;
        svc->tid          = 0ULL;
        svc->lastExitCode = exitCode;
        if (exitCode == 0LL) {
            svc->state           = ServiceState::Stopped;
            svc->nextRestartTick = 0ULL;
            return true;
        }
        if (svc->restartCount >= svc->maxRestarts) {
            svc->state           = ServiceState::Failed;
            svc->nextRestartTick = 0ULL;
            return true;
        }
        const uint32_t shift
            = svc->restartCount < kServiceMaxBackoffShift ? svc->restartCount : kServiceMaxBackoffShift;
        const uint64_t backoff    = kServiceBaseBackoffTicks << shift;
        const uint64_t targetTick = (nowTick <= UINT64_MAX - backoff) ? (nowTick + backoff) : UINT64_MAX;
        ++svc->restartCount;
        svc->nextRestartTick = targetTick;
        svc->state           = ServiceState::Restarting;
        outShouldRestart     = true;
        outNextTick          = targetTick;
        return true;
    }

    /// @brief Check whether a `Restarting` service passed its backoff deadline.
    /// @satisfies `VICTORIOS-SEC-DISP-001-02`
    /// @param serviceId Registered service identifier.
    /// @param nowTick Current scheduler timer tick.
    /// @return True when `state` is `Restarting` and `nowTick >= nextRestartTick`.
    constexpr bool canRestartNow(uint32_t serviceId, uint64_t nowTick) const noexcept
    {
        const SupervisedService* svc = findConst(serviceId);
        return (svc != nullptr) && (svc->state == ServiceState::Restarting) && (nowTick >= svc->nextRestartTick);
    }

    /// @brief Query the lifecycle state of a registered service.
    /// @param serviceId Registered service identifier.
    /// @return Current `ServiceState`, or `ServiceState::Failed` when unknown.
    constexpr ServiceState stateOf(uint32_t serviceId) const noexcept
    {
        const SupervisedService* svc = findConst(serviceId);
        return svc != nullptr ? svc->state : ServiceState::Failed;
    }

    /// @brief Query how many abnormal restarts `serviceId` consumed.
    /// @param serviceId Registered service identifier.
    /// @return Restart counter value, or zero when unknown.
    constexpr uint32_t restartCountOf(uint32_t serviceId) const noexcept
    {
        const SupervisedService* svc = findConst(serviceId);
        return svc != nullptr ? svc->restartCount : 0U;
    }

    /// @brief Return total count of registered services.
    /// @return Number of occupied supervisor slots.
    constexpr size_t serviceCount() const noexcept
    {
        size_t total = 0U;
        for (size_t i = 0U; i < kMaxSupervisedServices; ++i) {
            if (m_services[i].used)
                ++total;
        }
        return total;
    }

    /// @brief Return count of services latched in `ServiceState::Failed`.
    /// @return Number of permanently failed services.
    constexpr size_t failedCount() const noexcept
    {
        size_t total = 0U;
        for (size_t i = 0U; i < kMaxSupervisedServices; ++i) {
            if (m_services[i].used && (m_services[i].state == ServiceState::Failed))
                ++total;
        }
        return total;
    }

private:
    /// @brief Look up a mutable service entry by identifier.
    /// @param serviceId Registered service identifier.
    /// @return Pointer to matching entry, or `nullptr`.
    // misra-cpp23-exempt: MISRA-M23-019 (constexpr-cpp23) - returns mutable pointer to internal storage
    constexpr SupervisedService* findMutable(uint32_t serviceId) noexcept
    {
        for (size_t i = 0U; i < kMaxSupervisedServices; ++i) {
            if (m_services[i].used && (m_services[i].serviceId == serviceId))
                return &m_services[i];
        }
        return nullptr;
    }

    /// @brief Look up a read-only service entry by identifier.
    /// @param serviceId Registered service identifier.
    /// @return Const pointer to matching entry, or `nullptr`.
    constexpr const SupervisedService* findConst(uint32_t serviceId) const noexcept
    {
        for (size_t i = 0U; i < kMaxSupervisedServices; ++i) {
            if (m_services[i].used && (m_services[i].serviceId == serviceId))
                return &m_services[i];
        }
        return nullptr;
    }

    /// @brief Static table of supervised Ring-3 service descriptors.
    SupervisedService m_services[kMaxSupervisedServices] {};
};

} // namespace victorios::sys
