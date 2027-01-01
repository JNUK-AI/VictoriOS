#pragma once

#include <stddef.h>
#include <stdint.h>

namespace victorios::sys {

/// @brief Maximum POSIX signal number supported by ProcessSignalTable.
inline constexpr int32_t kMaxSignalNumber = 64;

/// @brief First real-time (queued) signal number; lower signals coalesce.
inline constexpr int32_t kSigRtMin = 32;

/// @brief Internal cancellation signal used to interrupt a blocked thread (`pthread_cancel`).
inline constexpr int32_t kSigNumCancel = kSigRtMin;

/// @brief Maximum queued real-time or standard signal metadata entries per process.
inline constexpr size_t kMaxSignalQueue = 128U;

/// @brief Signal action value selecting default kernel disposition (`SIG_DFL`).
inline constexpr uint64_t kSigActionDefault = 0ULL;

/// @brief Signal action value ignoring the signal (`SIG_IGN`).
inline constexpr uint64_t kSigActionIgnore = 1ULL;

/// @brief Signal mask operation adding bits to the blocked mask (`SIG_BLOCK`).
inline constexpr int32_t kSigMaskBlock = 0;

/// @brief Signal mask operation clearing bits from the blocked mask (`SIG_UNBLOCK`).
inline constexpr int32_t kSigMaskUnblock = 1;

/// @brief Signal mask operation replacing the blocked mask (`SIG_SETMASK`).
inline constexpr int32_t kSigMaskSet = 2;

/// @brief Signal action flag suppressing `SIGCHLD` on child stop/continue (`SA_NOCLDSTOP`).
inline constexpr uint32_t kSigFlagNoCldStop = 1U;

/// @brief Signal action flag passing `siginfo_t` and `ucontext_t` to `sa_sigaction`.
inline constexpr uint32_t kSigFlagSigInfo = 4U;

/// @brief Signal action flag supplying an explicit user trampoline (`SA_RESTORER`).
inline constexpr uint32_t kSigFlagRestorer = 0x04000000U;

/// @brief Signal action flag executing the handler on the alternate signal stack.
inline constexpr uint32_t kSigFlagOnStack = 0x08000000U;

/// @brief Signal action flag keeping the delivered signal unblocked inside its handler.
inline constexpr uint32_t kSigFlagNoDefer = 0x40000000U;

/// @brief Signal action flag resetting the disposition to `SIG_DFL` on entry.
inline constexpr uint32_t kSigFlagResetHand = 0x80000000U;

/// @brief Alternate stack status bit indicating execution inside the alternate stack.
inline constexpr uint32_t kAltStackOnStack = 1U;

/// @brief Alternate stack status bit disabling the alternate signal stack.
inline constexpr uint32_t kAltStackDisable = 2U;

/// @brief POSIX signal numbers handled by kernel signal disposition and delivery.
inline constexpr int32_t kSigNumHup = 1;
/// @brief POSIX interrupt signal number (`SIGINT`).
inline constexpr int32_t kSigNumInt = 2;
/// @brief POSIX quit signal number (`SIGQUIT`).
inline constexpr int32_t kSigNumQuit = 3;
/// @brief POSIX illegal instruction signal number (`SIGILL`).
inline constexpr int32_t kSigNumIll = 4;
/// @brief POSIX trace/breakpoint trap signal number (`SIGTRAP`).
inline constexpr int32_t kSigNumTrap = 5;
/// @brief POSIX abort signal number (`SIGABRT`).
inline constexpr int32_t kSigNumAbrt = 6;
/// @brief POSIX arithmetic exception signal number (`SIGFPE`).
inline constexpr int32_t kSigNumFpe = 8;
/// @brief POSIX uncatchable kill signal number (`SIGKILL`).
inline constexpr int32_t kSigNumBus = 7;

/// @brief `SIGKILL` — forceful termination.
inline constexpr int32_t kSigNumKill = 9;
/// @brief POSIX user signal 1 number (`SIGUSR1`).
inline constexpr int32_t kSigNumUsr1 = 10;
/// @brief POSIX segmentation fault signal number (`SIGSEGV`).
inline constexpr int32_t kSigNumSegv = 11;
/// @brief POSIX user signal 2 number (`SIGUSR2`).
inline constexpr int32_t kSigNumUsr2 = 12;
/// @brief POSIX broken pipe signal number (`SIGPIPE`).
inline constexpr int32_t kSigNumPipe = 13;
/// @brief POSIX real-time alarm timer signal number (`SIGALRM`).
inline constexpr int32_t kSigNumAlrm = 14;
/// @brief POSIX virtual interval timer signal number (`SIGVTALRM`).
inline constexpr int32_t kSigNumVtAlrm = 26;
/// @brief POSIX profiling interval timer signal number (`SIGPROF`).
inline constexpr int32_t kSigNumProf = 27;
/// @brief Number of per-process interval timers (`ITIMER_REAL`, `ITIMER_VIRTUAL`, `ITIMER_PROF`).
inline constexpr size_t kItimerCount = 3U;
/// @brief Interval timer slot index for `ITIMER_REAL` (wall-clock, `SIGALRM`).
inline constexpr size_t kItimerReal = 0U;
/// @brief Interval timer slot index for `ITIMER_VIRTUAL` (process user `CPU` time, `SIGVTALRM`).
inline constexpr size_t kItimerVirtual = 1U;
/// @brief Interval timer slot index for `ITIMER_PROF` (user plus system `CPU` time, `SIGPROF`).
inline constexpr size_t kItimerProf = 2U;
/// @brief Default signal number for an interval timer slot.
/// @param which Interval timer slot index in `[0, 2]`.
/// @return `SIGALRM`, `SIGVTALRM`, or `SIGPROF` for the slot.
/// @satisfies VICTORIOS-SRV-POSIX-001-07
constexpr int32_t defaultItimerSignal(size_t which) noexcept
{
    if (which == kItimerVirtual)
        return kSigNumVtAlrm;
    if (which == kItimerProf)
        return kSigNumProf;
    return kSigNumAlrm;
}
/// @brief POSIX termination signal number (`SIGTERM`).
inline constexpr int32_t kSigNumTerm = 15;
/// @brief POSIX child exit signal number (`SIGCHLD`).
inline constexpr int32_t kSigNumChld = 17;
/// @brief POSIX continue signal number (`SIGCONT`).
inline constexpr int32_t kSigNumCont = 18;
/// @brief POSIX uncatchable stop signal number (`SIGSTOP`).
inline constexpr int32_t kSigNumStop = 19;
/// @brief POSIX terminal stop signal number (`SIGTSTP`).
inline constexpr int32_t kSigNumTstp = 20;
/// @brief POSIX terminal input stop signal number (`SIGTTIN`).
inline constexpr int32_t kSigNumTtin = 21;
/// @brief POSIX terminal output stop signal number (`SIGTTOU`).
inline constexpr int32_t kSigNumTtou = 22;
/// @brief POSIX urgent socket condition signal number (`SIGURG`).
inline constexpr int32_t kSigNumUrg = 23;
/// @brief POSIX window size change signal number (`SIGWINCH`).
inline constexpr int32_t kSigNumWinch = 28;

/// @brief Kernel representation of one POSIX `sigaction` entry.
/// @satisfies VICTORIOS-SRV-POSIX-001-07
struct KernelSigAction {
    /// @brief Handler address, `kSigActionDefault`, or `kSigActionIgnore`.
    uint64_t handler { kSigActionDefault };
    /// @brief Action flag bits (`kSigFlag*`).
    uint32_t flags { 0U };
    /// @brief Reserved padding for alignment.
    uint32_t reserved { 0U };
    /// @brief User trampoline address invoked when the signal handler returns.
    uint64_t restorer { 0ULL };
    /// @brief Signal mask bits applied during handler execution.
    uint64_t mask { 0ULL };
};

/// @brief Queued signal payload metadata for `siginfo_t` delivery.
/// @satisfies VICTORIOS-SRV-POSIX-001-07
struct PendingSigInfo {
    /// @brief Signal number in range `[1, 64]`, or zero when free.
    int32_t sig { 0 };
    /// @brief Origin code (`SI_USER`, `SI_QUEUE`, or fault reason).
    int32_t code { 0 };
    /// @brief Sending process or thread identifier.
    int32_t pid { 0 };
    /// @brief Reserved alignment field.
    uint32_t reserved { 0U };
    /// @brief Queued 64-bit `sigval` payload or fault address.
    uint64_t valueOrAddr { 0ULL };
    /// @brief Target kernel thread identifier for thread-directed signals, or zero for process-wide signals.
    uint64_t targetTid { 0ULL };
};

/// @brief Ring-3 stack frame pushed by the microkernel when entering a signal handler.
/// @satisfies VICTORIOS-SRV-POSIX-001-07
struct UserSignalFrame {
    /// @brief User return address pointing to the `SigReturn` restorer stub.
    uint64_t restorerAddr { 0ULL };
    /// @brief Saved user `R15` register.
    uint64_t r15 { 0ULL };
    /// @brief Saved user `R14` register.
    uint64_t r14 { 0ULL };
    /// @brief Saved user `R13` register.
    uint64_t r13 { 0ULL };
    /// @brief Saved user `R12` register.
    uint64_t r12 { 0ULL };
    /// @brief Saved user `R11` register.
    uint64_t r11 { 0ULL };
    /// @brief Saved user `R10` register.
    uint64_t r10 { 0ULL };
    /// @brief Saved user `R9` register.
    uint64_t r9 { 0ULL };
    /// @brief Saved user `R8` register.
    uint64_t r8 { 0ULL };
    /// @brief Saved user `RBP` register.
    uint64_t rbp { 0ULL };
    /// @brief Saved user `RDI` register.
    uint64_t rdi { 0ULL };
    /// @brief Saved user `RSI` register.
    uint64_t rsi { 0ULL };
    /// @brief Saved user `RDX` register.
    uint64_t rdx { 0ULL };
    /// @brief Saved user `RCX` register.
    uint64_t rcx { 0ULL };
    /// @brief Saved user `RBX` register.
    uint64_t rbx { 0ULL };
    /// @brief Saved user `RAX` register or syscall return value.
    uint64_t rax { 0ULL };
    /// @brief Saved user `RIP` instruction pointer.
    uint64_t rip { 0ULL };
    /// @brief Saved user `RFLAGS` register.
    uint64_t rflags { 0ULL };
    /// @brief Saved user `RSP` stack pointer.
    uint64_t rsp { 0ULL };
    /// @brief Saved thread signal mask restored on `SigReturn`.
    uint64_t savedSigMask { 0ULL };
    /// @brief Saved `inSigSuspend` state flag.
    uint64_t savedInSigSuspend { 0ULL };
    /// @brief ABI-compatible 128-byte `siginfo_t` block passed as handler `arg1`.
    alignas(16) uint8_t sigInfoBytes[128] {};
    /// @brief ABI-compatible `ucontext_t` block passed as handler `arg2`.
    alignas(16) uint8_t ucontextBytes[1024] {};
};

/// @brief Convert a 1-based signal number to its single-bit mask (`0` when out of range).
/// @param sig Signal number in `[1, 64]`.
/// @return Bitmask with bit `sig - 1` set, or zero for invalid numbers.
/// @satisfies VICTORIOS-SRV-POSIX-001-07
constexpr uint64_t signalBit(int32_t sig) noexcept
{
    if ((sig < 1) || (sig > kMaxSignalNumber))
        return 0ULL;
    return 1ULL << static_cast<uint32_t>(sig - 1);
}

/// @brief Fixed-capacity per-process signal disposition, pending queue, and timer state.
/// @satisfies VICTORIOS-SRV-POSIX-001-07
class ProcessSignalTable {
public:
    /// @brief Construct a default-initialised ProcessSignalTable.
    constexpr ProcessSignalTable() noexcept = default;

    /// @brief Reset all dispositions, queued signals, and interval timer state.
    constexpr void resetAll() noexcept
    {
        for (size_t i = 0U; i < static_cast<size_t>(kMaxSignalNumber); ++i)
            m_actions[i] = KernelSigAction {};
        for (size_t i = 0U; i < kMaxSignalQueue; ++i)
            m_queue[i] = PendingSigInfo {};
        m_processPending = 0ULL;
        for (size_t i = 0U; i < kItimerCount; ++i) {
            m_itimerDeadlineTick[i]  = 0ULL;
            m_itimerIntervalTicks[i] = 0ULL;
        }
    }

    /// @brief Drop all pending process-directed signals and queued metadata.
    /// @note Used on fork: a child starts with an empty pending signal set.
    constexpr void clearPending() noexcept
    {
        for (size_t i = 0U; i < kMaxSignalQueue; ++i)
            m_queue[i] = PendingSigInfo {};
        m_processPending = 0ULL;
    }

    /// @brief Reset caught handlers to `SIG_DFL` after `execve`, preserving `SIG_IGN`.
    constexpr void resetForExec() noexcept
    {
        for (size_t i = 0U; i < static_cast<size_t>(kMaxSignalNumber); ++i) {
            if (m_actions[i].handler != kSigActionIgnore)
                m_actions[i] = KernelSigAction {};
        }
        for (size_t i = 0U; i < kItimerCount; ++i) {
            m_itimerDeadlineTick[i]  = 0ULL;
            m_itimerIntervalTicks[i] = 0ULL;
        }
    }

    /// @brief Read the installed KernelSigAction for signal `sig`.
    /// @param sig Signal number in `[1, 64]`.
    /// @return Copy of the stored KernelSigAction, or default on invalid signal.
    constexpr KernelSigAction getAction(int32_t sig) const noexcept
    {
        if ((sig < 1) || (sig > kMaxSignalNumber))
            return KernelSigAction {};
        return m_actions[static_cast<size_t>(sig - 1)];
    }

    /// @brief Install a new KernelSigAction for signal `sig` (rejects `SIGKILL` and `SIGSTOP`).
    /// @param sig Signal number in `[1, 64]`.
    /// @param act New action descriptor.
    /// @return True when stored cleanly, or false on invalid or uncatchable signal.
    // misra-cpp23-exempt: MISRA-M23-019 (constexpr-cpp23) - mutates state via member call, reference, or local pointer
    constexpr bool setAction(int32_t sig, const KernelSigAction& act) noexcept
    {
        if ((sig < 1) || (sig > kMaxSignalNumber) || (sig == kSigNumKill) || (sig == kSigNumStop))
            return false;
        m_actions[static_cast<size_t>(sig - 1)] = act;
        return true;
    }

    /// @brief Return a 64-bit bitmask of all signals currently set to `SIG_IGN`.
    /// @return Bitmask where bit `sig - 1` is set when `sig` is ignored.
    constexpr uint64_t ignoredMask() const noexcept
    {
        uint64_t mask = 0ULL;
        for (int32_t sig = 1; sig <= kMaxSignalNumber; ++sig) {
            if (m_actions[static_cast<size_t>(sig - 1)].handler == kSigActionIgnore)
                mask |= signalBit(sig);
        }
        return mask;
    }

    /// @brief Compute an updated blocked signal mask while keeping `SIGKILL` and `SIGSTOP` unblocked.
    /// @param how Operation (`kSigMaskBlock`, `kSigMaskUnblock`, or `kSigMaskSet`).
    /// @param setMask Operand bitmask.
    /// @param currentMask Existing thread signal mask.
    /// @param outValid Output set false when `how` is invalid.
    /// @return Resulting sanitised 64-bit signal mask.
    static constexpr uint64_t applyMask(int32_t how, uint64_t setMask, uint64_t currentMask, bool& outValid) noexcept
    {
        outValid      = true;
        uint64_t next = currentMask;
        if (how == kSigMaskBlock)
            next = currentMask | setMask;
        else if (how == kSigMaskUnblock)
            next = currentMask & ~setMask;
        else if (how == kSigMaskSet)
            next = setMask;
        else
            outValid = false;

        next &= ~(signalBit(kSigNumKill) | signalBit(kSigNumStop));
        return next;
    }

    /// @brief Return true when the default disposition of `sig` ends the process.
    /// @param sig Signal number in `[1, 64]`.
    /// @return False for `SIGCHLD`, `SIGURG`, `SIGWINCH`, `SIGCONT`, and the stop signals; true otherwise.
    static constexpr bool defaultTerminates(int32_t sig) noexcept
    {
        if ((sig < 1) || (sig > kMaxSignalNumber))
            return false;
        return (sig != kSigNumChld) && (sig != kSigNumUrg) && (sig != kSigNumWinch) && (sig != kSigNumCont)
            && !defaultStops(sig);
    }

    /// @brief Return true when the default disposition of `sig` stops the process.
    /// @param sig Signal number in `[1, 64]`.
    /// @return True for `SIGSTOP`, `SIGTSTP`, `SIGTTIN`, and `SIGTTOU`.
    static constexpr bool defaultStops(int32_t sig) noexcept
    {
        return (sig == kSigNumStop) || (sig == kSigNumTstp) || (sig == kSigNumTtin) || (sig == kSigNumTtou);
    }

    /// @brief Remove all pending instances of signal `sig` from the process bitmask and queue.
    /// @param sig Signal number in `[1, 64]` to discard.
    // misra-cpp23-exempt: MISRA-M23-019 (constexpr-cpp23) - mutates state via member call, reference, or local pointer
    constexpr void discardPendingSignal(int32_t sig) noexcept
    {
        const uint64_t bit = signalBit(sig);
        if (bit == 0ULL)
            return;
        m_processPending &= ~bit;
        for (size_t i = 0U; i < kMaxSignalQueue; ++i) {
            if (m_queue[i].sig == sig)
                m_queue[i] = PendingSigInfo {};
        }
    }

    /// @brief Queue a signal and optional metadata into the process pending bitmask and queue.
    /// @param info Signal metadata with valid `sig` in `[1, 64]`.
    /// @return True when recorded cleanly, or false on invalid signal.
    constexpr bool enqueueSignal(const PendingSigInfo& info) noexcept
    {
        const uint64_t bit = signalBit(info.sig);
        if (bit == 0ULL)
            return false;
        discardConflictingJobSignals(info.sig);
        m_processPending |= bit;
        // Standard (non-real-time) signals coalesce, but retain siginfo metadata (e.g. SIGCHLD CLD_*).
        if ((info.sig < kSigRtMin) && tryCoalesceStandardSignal(info))
            return true;
        for (size_t i = 0U; i < kMaxSignalQueue; ++i) {
            if (m_queue[i].sig == 0) {
                m_queue[i] = info;
                return true;
            }
        }
        return false;
    }

private:
    /// @brief Discard pending stop or continue signals superseded by `sig`.
    /// @param sig Newly queued signal number.
    constexpr void discardConflictingJobSignals(int32_t sig) noexcept
    {
        if (sig == kSigNumCont) {
            discardPendingSignal(kSigNumStop);
            discardPendingSignal(kSigNumTstp);
            discardPendingSignal(kSigNumTtin);
            discardPendingSignal(kSigNumTtou);
        } else if (defaultStops(sig)) {
            discardPendingSignal(kSigNumCont);
        }
        // else: intentionally unhandled
    }

    /// @brief Coalesce a standard signal into an existing queue slot or skip empty metadata.
    /// @param info Standard signal metadata.
    /// @return True when coalesced and no new queue slot is needed.
    // misra-cpp23-exempt: MISRA-M23-019 (constexpr-cpp23) - mutates state via member call, reference, or local pointer
    constexpr bool tryCoalesceStandardSignal(const PendingSigInfo& info) noexcept
    {
        if ((info.code == 0) && (info.pid == 0) && (info.valueOrAddr == 0ULL))
            return true;
        for (size_t i = 0U; i < kMaxSignalQueue; ++i) {
            if ((m_queue[i].sig == info.sig) && (m_queue[i].targetTid == 0ULL)) {
                m_queue[i] = info;
                return true;
            }
        }
        return false;
    }

public:
    /// @brief Queue metadata for a thread-directed signal without marking it process-wide pending.
    /// @param info Signal metadata with valid `sig` in `[1, 64]` and non-zero `targetTid`.
    /// @return True when recorded cleanly, or false on invalid signal.
    // misra-cpp23-exempt: MISRA-M23-019 (constexpr-cpp23) - mutates state via member call, reference, or local pointer
    constexpr bool enqueueThreadSignal(const PendingSigInfo& info) noexcept
    {
        if (signalBit(info.sig) == 0ULL)
            return false;
        // Standard (non-real-time) signals coalesce unless queued with sigqueue (SI_QUEUE = -1).
        if ((info.sig < kSigRtMin) && (info.code != -1))
            return true;
        for (size_t i = 0U; i < kMaxSignalQueue; ++i) {
            if (m_queue[i].sig == 0) {
                m_queue[i] = info;
                return true;
            }
        }
        return false;
    }

    /// @brief Pop the lowest-numbered deliverable signal matching `(threadPending | processPending) & allowedMask`.
    /// @param threadPending Thread-directed pending bitmask updated on pop.
    /// @param allowedMask Bitmask of signals currently eligible for delivery.
    /// @param outInfo Output metadata populated from the queue or synthesized with zero value.
    /// @param callerTid Calling kernel thread identifier used to match thread-directed metadata, or zero.
    /// @return True when a signal was popped into `outInfo`.
    constexpr bool popDeliverable(
        // misra-cpp23-exempt: MISRA-M23-020 (constexpr-cpp23) - clears bit in threadPending
        uint64_t& threadPending, uint64_t allowedMask, PendingSigInfo& outInfo, uint64_t callerTid = 0ULL) noexcept
    {
        const uint64_t combined = (threadPending | m_processPending) & allowedMask;
        if (combined == 0ULL)
            return false;

        for (int32_t sig = 1; sig <= kMaxSignalNumber; ++sig) {
            const uint64_t bit = signalBit(sig);
            if ((combined & bit) == 0ULL)
                continue;
            if (!popQueuedInfo(sig, callerTid, outInfo)) {
                outInfo     = PendingSigInfo {};
                outInfo.sig = sig;
            }
            if ((threadPending & bit) != 0ULL) {
                if (!hasQueuedSignal(sig, callerTid))
                    threadPending &= ~bit;
            } else if (!hasQueuedSignal(sig, 0ULL)) {
                m_processPending &= ~bit;
            }
            // else: intentionally unhandled
            return true;
        }
        return false;
    }

private:
    /// @brief Pop the first queued metadata entry matching `sig` and `callerTid`.
    /// @param sig Signal number to match.
    /// @param callerTid Calling kernel thread identifier, or zero.
    /// @param outInfo Output metadata populated on match.
    /// @return True when a queued entry was found and cleared.
    // misra-cpp23-exempt: MISRA-M23-019 (constexpr-cpp23) - mutates state via member call, reference, or local pointer
    constexpr bool popQueuedInfo(int32_t sig, uint64_t callerTid, PendingSigInfo& outInfo) noexcept
    {
        for (size_t i = 0U; i < kMaxSignalQueue; ++i) {
            if ((m_queue[i].sig == sig)
                && ((m_queue[i].targetTid == 0ULL) || (callerTid == 0ULL) || (m_queue[i].targetTid == callerTid))) {
                outInfo    = m_queue[i];
                m_queue[i] = PendingSigInfo {};
                return true;
            }
        }
        return false;
    }

    /// @brief Check whether another queued instance of `sig` remains for `targetTid`.
    /// @param sig Signal number to check.
    /// @param targetTid Target thread identifier, or zero for process-wide signals.
    /// @return True when at least one matching entry remains queued.
    constexpr bool hasQueuedSignal(int32_t sig, uint64_t targetTid) const noexcept
    {
        for (size_t i = 0U; i < kMaxSignalQueue; ++i) {
            if ((m_queue[i].sig == sig) && (m_queue[i].targetTid == targetTid))
                return true;
        }
        return false;
    }

public:
    /// @brief Return the process-wide pending signal bitmask.
    /// @return Bitmask of pending process signals.
    constexpr uint64_t processPendingMask() const noexcept
    {
        return m_processPending;
    }

    /// @brief Atomically load the process-wide pending signal bitmask for lock-free fast checks.
    /// @return Snapshot bitmask of pending process signals.
    uint64_t processPendingMaskAtomic() const noexcept
    {
        return __atomic_load_n(&m_processPending, __ATOMIC_RELAXED);
    }

    /// @brief Parameters for arming or cancelling one per-process interval timer.
    /// @satisfies VICTORIOS-SRV-POSIX-001-07
    struct ItimerSpec {
        /// @brief Interval timer slot (`kItimerReal`, `kItimerVirtual`, `kItimerProf`).
        size_t which { 0U };
        /// @brief Current monotonic kernel timer tick.
        uint64_t nowTick { 0ULL };
        /// @brief Current `CPU` tick baseline (`user` for `ITIMER_VIRTUAL`, `user+sys` for `ITIMER_PROF`).
        uint64_t cpuTicks { 0ULL };
        /// @brief Initial expiration delta in ticks (`0` disables timer).
        uint64_t valueTicks { 0ULL };
        /// @brief Periodic reload ticks after initial expiration.
        uint64_t intervalTicks { 0ULL };
        /// @brief Signal number delivered on expiry, or `-1` for the slot default.
        int32_t sig { -1 };
    };

    /// @brief Arm or cancel one per-process interval timer.
    /// @param spec Interval timer slot, baselines, reload period, and optional signal number.
    constexpr void setItimer(const ItimerSpec& spec) noexcept
    {
        if (spec.which >= kItimerCount) {
            return;
        }
        const uint64_t base               = (spec.which == kItimerReal) ? spec.nowTick : spec.cpuTicks;
        m_itimerDeadlineTick[spec.which]  = (spec.valueTicks > 0ULL) ? saturatingAddTicks(base, spec.valueTicks) : 0ULL;
        m_itimerIntervalTicks[spec.which] = spec.intervalTicks;
        m_itimerSig[spec.which]
            = ((spec.sig >= 1) && (spec.sig <= kMaxSignalNumber)) ? spec.sig : defaultItimerSignal(spec.which);
    }

    /// @brief Advance all interval timers and fire armed signals that are due.
    /// @param nowTick Current monotonic kernel timer tick.
    /// @param cpuUserTicks Current process user `CPU` tick sum.
    /// @param cpuTotalTicks Current process user plus system `CPU` tick sum.
    /// @return Bitmask of interval timer slots that expired at this tick.
    constexpr uint64_t tickItimerMask(uint64_t nowTick, uint64_t cpuUserTicks, uint64_t cpuTotalTicks) noexcept
    {
        uint64_t fired = 0ULL;
        for (size_t w = 0U; w < kItimerCount; ++w) {
            const uint64_t base = (w == kItimerReal) ? nowTick : (w == kItimerVirtual) ? cpuUserTicks : cpuTotalTicks;
            if ((m_itimerDeadlineTick[w] == 0ULL) || (base < m_itimerDeadlineTick[w])) {
                continue;
            }
            PendingSigInfo alrm {};
            alrm.sig  = m_itimerSig[w];
            alrm.code = -2;
            // misra-cpp23-exempt: MISRA-M23-039 (best-effort-cleanup) - best-effort signal or scheduler notification
            (void)enqueueSignal(alrm);
            if (m_itimerIntervalTicks[w] > 0ULL) {
                m_itimerDeadlineTick[w] = saturatingAddTicks(base, m_itimerIntervalTicks[w]);
            } else {
                m_itimerDeadlineTick[w] = 0ULL;
            }
            fired |= (1ULL << w);
        }
        return fired;
    }

    /// @brief Add a relative scheduler tick delta to `base` without 64-bit wrap-around.
    /// @param base Current monotonic tick counter.
    /// @param delta Relative tick timeout delta.
    /// @return Saturated sum capped at `UINT64_MAX`.
    static constexpr uint64_t saturatingAddTicks(uint64_t base, uint64_t delta) noexcept
    {
        return (delta > (UINT64_MAX - base)) ? UINT64_MAX : (base + delta);
    }

    /// @brief Advance all interval timers and fire armed signals that are due.
    /// @param nowTick Current monotonic kernel timer tick.
    /// @param cpuUserTicks Current process user `CPU` tick sum.
    /// @param cpuTotalTicks Current process user plus system `CPU` tick sum.
    /// @return True when at least one timer expired at this tick.
    constexpr bool tickItimer(uint64_t nowTick, uint64_t cpuUserTicks, uint64_t cpuTotalTicks) noexcept
    {
        return tickItimerMask(nowTick, cpuUserTicks, cpuTotalTicks) != 0ULL;
    }

    /// @brief Return the signal number configured for an interval timer slot.
    /// @param which Interval timer slot index in `[0, 2]`.
    /// @return POSIX signal number delivered when the timer expires.
    constexpr int32_t itimerSignal(size_t which) const noexcept
    {
        if (which >= kItimerCount)
            return kSigNumAlrm;
        return m_itimerSig[which];
    }

    /// @brief Query remaining ticks and reload interval for one interval timer.
    /// @param which Interval timer slot (`kItimerReal`, `kItimerVirtual`, `kItimerProf`).
    /// @param nowTick Current monotonic kernel timer tick.
    /// @param cpuTicks Current `CPU` tick baseline for the timer slot.
    /// @param outRemaining Output remaining ticks until next expiration.
    /// @param outInterval Output periodic reload interval in ticks.
    constexpr void getItimer(
        size_t which, uint64_t nowTick, uint64_t cpuTicks, uint64_t& outRemaining, uint64_t& outInterval) const noexcept
    {
        if (which >= kItimerCount) {
            outRemaining = 0ULL;
            outInterval  = 0ULL;
            return;
        }
        const uint64_t base = (which == kItimerReal) ? nowTick : cpuTicks;
        outRemaining        = (m_itimerDeadlineTick[which] > base) ? (m_itimerDeadlineTick[which] - base) : 0ULL;
        outInterval         = m_itimerIntervalTicks[which];
    }

    /// @brief Compute a 16-byte-aligned UserSignalFrame base address on the normal or alternate stack.
    /// @param userRsp Current user stack pointer.
    /// @param altBase Alternate signal stack base address.
    /// @param altSize Alternate signal stack byte size.
    /// @param altFlags Alternate signal stack flags (`kAltStackDisable`, `kAltStackOnStack`).
    /// @param actionFlags Installed action flags (`kSigFlagOnStack`).
    /// @return Aligned virtual address where `UserSignalFrame` fits cleanly, or zero on bad stack.
    static constexpr uint64_t computeSignalFrameAddr(
        uint64_t userRsp, uint64_t altBase, uint64_t altSize, uint32_t altFlags, uint32_t actionFlags) noexcept
    {
        uint64_t top = 0ULL;
        if (((actionFlags & kSigFlagOnStack) != 0U) && ((altFlags & kAltStackDisable) == 0U) && (altBase != 0ULL)
            && (altSize >= sizeof(UserSignalFrame) + 64ULL)) {
            const bool alreadyOnAlt = ((userRsp >= altBase) && (userRsp <= altBase + altSize));
            top                     = alreadyOnAlt ? userRsp : (altBase + altSize);
        } else {
            if (userRsp <= sizeof(UserSignalFrame) + 128ULL + 32ULL)
                return 0ULL;
            top = userRsp - 128ULL;
        }
        if (top <= sizeof(UserSignalFrame) + 16ULL)
            return 0ULL;
        // Align so (frameAddr + 8) is 16-byte aligned; restorerAddr sits at frameAddr (rsp % 16 == 8 on call).
        const uint64_t rawAddr = top - sizeof(UserSignalFrame);
        return (rawAddr & ~0xFULL) - 8ULL;
    }

private:
    /// @brief Installed disposition entries for signals `1..64`.
    KernelSigAction m_actions[kMaxSignalNumber] {};
    /// @brief Pending `siginfo_t` queue entries.
    PendingSigInfo m_queue[kMaxSignalQueue] {};
    /// @brief Process-wide pending signal bitmask (`bit = sig - 1`).
    uint64_t m_processPending { 0ULL };
    /// @brief Next expiration baseline tick per interval timer slot (`0` when disarmed).
    uint64_t m_itimerDeadlineTick[kItimerCount] {};
    /// @brief Periodic reload interval in ticks per interval timer slot.
    uint64_t m_itimerIntervalTicks[kItimerCount] {};
    /// @brief Signal number delivered when each interval timer slot fires.
    int32_t m_itimerSig[kItimerCount] { kSigNumAlrm, kSigNumVtAlrm, kSigNumProf };
};

} // namespace victorios::sys
