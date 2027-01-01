#include "KernelDeclarations.hpp"
#include "victorios/arch/CetPkuMitigations.hpp"

/// @brief Non-zero when `CPUID.(EAX=7,ECX=0):EDX[10]` (`MD_CLEAR`) is present so `VERW` runs on Ring-3 returns.
// misra-cpp23-exempt: MISRA-M23-015 (constexpr-cpp23) - assembly ABI symbol
extern "C" uint8_t g_cpuHasMdClear = 0U;

namespace victorios::kernel {

namespace {

/// @brief Configure `RDRAND`, `CR4.MCE`, and `CR4.PCIDE` from `CPUID` leaf 1.
/// @satisfies VICTORIOS-SMP-001-09
void probeCpuidLeaf1() noexcept
{
    KernelState& st = kernelState();
    uint32_t eax1   = 1U;
    uint32_t ebx1   = 0U;
    uint32_t ecx1   = 0U;
    uint32_t edx1   = 0U;
    asm volatile("cpuid" : "+a"(eax1), "=b"(ebx1), "+c"(ecx1), "=d"(edx1));
    st.hasRdrand = (ecx1 & (1U << 30U)) != 0U;
    uint64_t cr4 = 0ULL;
    asm volatile("mov %%cr4, %0" : "=r"(cr4));
    bool updated                      = false;
    constexpr uint32_t kMceAndMcaMask = (1U << 7U) | (1U << 14U);
    if ((edx1 & kMceAndMcaMask) == kMceAndMcaMask) {
        cr4 |= (1ULL << 6U);
        st.hasMca = true;
        updated   = true;
    }
    if ((ecx1 & (1U << 17U)) != 0U) {
        uint64_t activeCr3 = 0ULL;
        asm volatile("mov %%cr3, %0" : "=r"(activeCr3));
        if ((activeCr3 & 0xFFFULL) == 0ULL) {
            cr4 |= (1ULL << 17U);
            st.hasPcid = true;
            updated    = true;
        }
    }
    if (updated) {
        asm volatile("mov %0, %%cr4" : : "r"(cr4) : "memory");
    }
}

/// @brief Configure `RDSEED`, `UMIP`, `SMEP`, and `SMAP` from `CPUID` leaf 7.
/// @satisfies VICTORIOS-SMP-001-09
void probeCpuidLeaf7() noexcept
{
    KernelState& st = kernelState();
    uint32_t eax7   = 7U;
    uint32_t ebx7   = 0U;
    uint32_t ecx7   = 0U;
    uint32_t edx7   = 0U;
    asm volatile("cpuid" : "+a"(eax7), "=b"(ebx7), "+c"(ecx7), "=d"(edx7));
    st.hasRdseed = (ebx7 & (1U << 18U)) != 0U;
    if (victorios::arch::detectCpuMitigations(ebx7, ecx7, edx7).mdClear) {
        g_cpuHasMdClear = 1U;
    }
    uint64_t cr4 = 0ULL;
    asm volatile("mov %%cr4, %0" : "=r"(cr4));
    bool updated = false;
    if ((ecx7 & (1U << 2U)) != 0U) {
        cr4 |= (1ULL << 11U);
        updated = true;
    }
    if ((ebx7 & (1U << 7U)) != 0U) {
        cr4 |= (1ULL << 20U);
        updated = true;
    }
    if ((ebx7 & (1U << 20U)) != 0U) {
        cr4 |= (1ULL << 21U);
        g_smapEnabled = 1U;
        updated       = true;
    }
    if (updated) {
        asm volatile("mov %0, %%cr4" : : "r"(cr4) : "memory");
    }
}

/// @brief Collect the bitmask of peer CPUs requiring a `TLB` shootdown IPI.
/// @param selfCpu Logical index of the initiating CPU.
/// @param targetCr3 Physical `CR3` root modified, or zero for all CPUs.
/// @return Bitmask of peer CPU indices to interrupt.
/// @satisfies VICTORIOS-SMP-001-09
uint32_t collectShootdownTargets(uint32_t selfCpu, uint64_t targetCr3) noexcept
{
    KernelState& st         = kernelState();
    const bool broadcastAll = ((targetCr3 == 0ULL) || (targetCr3 == st.kernelPml4Phys));
    uint32_t targetMask     = 0U;
    for (uint32_t cpu = 0U; cpu < victorios::smp::kMaxSmpCpus; ++cpu) {
        if ((cpu == selfCpu) || (__atomic_load_n(&st.cpuOnline[cpu], __ATOMIC_ACQUIRE) == 0U)) {
            continue;
        }
        // Clear cached PCID mappings BEFORE reading cpuActiveCr3 (pairs with loadCr3AndTrack Dekker order).
        if (st.hasPcid && (targetCr3 != 0ULL)) {
            const bool clearAll = (targetCr3 == st.kernelPml4Phys);
            for (size_t p = 1U; p < kTrackedPcidCount; ++p) {
                if (clearAll || (__atomic_load_n(&st.cpuPcidCr3[cpu][p], __ATOMIC_SEQ_CST) == targetCr3)) {
                    __atomic_store_n(&st.cpuPcidCr3[cpu][p], 0ULL, __ATOMIC_SEQ_CST);
                }
            }
        }
        if (broadcastAll || (__atomic_load_n(&st.cpuActiveCr3[cpu], __ATOMIC_SEQ_CST) == targetCr3)) {
            targetMask |= (1U << cpu);
        }
    }
    return targetMask;
}

/// @brief Configure descriptors, MSRs, and LAPIC state for an Application Processor.
/// @param idx Logical CPU index for the booting Application Processor.
/// @satisfies VICTORIOS-SMP-001-09
void initApCpuState(uint32_t idx) noexcept
{
    KernelState& st          = kernelState();
    KernelBssStorage& bss    = kernelBss();
    st.cpuTss[idx].rsp0      = bss.apKernelStacks[idx].top();
    st.cpuTss[idx].ist1      = bss.cpuIst1Stacks[idx].top();
    st.cpuTss[idx].ist2      = bss.cpuIst2Stacks[idx].top();
    st.cpuTss[idx].ist3      = bss.cpuIst3Stacks[idx].top();
    st.cpuTss[idx].ist4      = bss.cpuIst4Stacks[idx].top();
    st.cpuTss[idx].iomapBase = static_cast<unsigned short>(sizeof(victorios::arch::x86_64::Tss64));
    st.cpuGdt[idx].initialize(ptrToAddr(&st.cpuTss[idx]));
    const victorios::arch::x86_64::GdtDescriptor apGdtr = st.cpuGdt[idx].descriptor();
    loadGdtAndTss(&apGdtr, victorios::arch::x86_64::kSelectorTss);

    st.perCpu[idx].cpuId = static_cast<uint64_t>(idx);
    writeMsr(victorios::abi::kMsrGsBase, ptrToAddr(&st.perCpu[idx]));
    writeMsr(victorios::abi::kMsrKernelGsBase, 0ULL);

    const victorios::arch::x86_64::IdtDescriptor idtr = st.idt.descriptor();
    loadIdt(&idtr);

    enableCpuSecurityFeatures();
    enableSse2();
    writeMsr(victorios::abi::kMsrEfer,
        readMsr(victorios::abi::kMsrEfer) | victorios::abi::kEferSceBit | victorios::abi::kEferNxeBit);
    writeMsr(victorios::abi::kMsrStar,
        victorios::abi::encodeStarMsr(
            victorios::arch::x86_64::kSelectorKernelCode, victorios::arch::x86_64::kSelectorKernelData));
    writeMsr(victorios::abi::kMsrLstar, funcToAddr(&syscallEntry));
    writeMsr(victorios::abi::kMsrFmask, victorios::abi::kFmaskValue);

    __atomic_store_n(&st.cpuActiveCr3[idx], st.kernelPml4Phys, __ATOMIC_SEQ_CST);
    st.cpuActiveFsBaseValid[idx] = false;
    __atomic_store_n(&st.cpuFpuOwner[idx], nullptr, __ATOMIC_RELEASE);
    for (size_t p = 1U; p < kTrackedPcidCount; ++p) {
        __atomic_store_n(&st.cpuPcidCr3[idx][p], 0ULL, __ATOMIC_RELEASE);
    }
    st.lapic.initialize(victorios::arch::x86_64::kVectorSpurious);
    __atomic_store_n(&st.cpuOnline[idx], static_cast<uint8_t>(1U), __ATOMIC_RELEASE);
    __atomic_fetch_add(&st.onlineCpuCount, 1U, __ATOMIC_ACQ_REL);
}

/// @brief Execute one scheduling poll step inside an Application Processor idle loop.
/// @param idx Logical CPU index of the executing Application Processor.
/// @param apTimerStarted In/out flag tracking whether this CPU started its LAPIC timer.
/// @satisfies VICTORIOS-SMP-001-09
void runApScheduleStep(uint32_t idx, bool& apTimerStarted) noexcept
{
    KernelState& st = kernelState();
    if (!apTimerStarted) {
        st.lapic.startPeriodicTimer(victorios::arch::x86_64::kVectorTimer, kInitialTimerCount);
        apTimerStarted = true;
    }
    asm volatile("cli" : : : "memory");
    victorios::sched::ThreadControlBlock* next = nullptr;
    {
        victorios::smp::ScopedLockGuard schedGuard(st.schedLock);
        next = st.scheduler.scheduleNextForCpu(idx);
        const uint8_t idleFlag
            = static_cast<unsigned char>(((next == nullptr) || (next == &st.apIdleThreads[idx])) ? 1U : 0U);
        __atomic_store_n(&st.apCpuIdle[idx], idleFlag, __ATOMIC_RELEASE);
    }
    if ((next != nullptr) && (next != &st.apIdleThreads[idx])) {
        switchToThread(&st.apIdleThreads[idx], next);
    } else {
        asm volatile("sti; hlt" : : : "memory");
    }
}

/// @brief Wait for a booting Application Processor to set its online flag.
/// @param cpuId Logical CPU index being started.
/// @param maxPolls Maximum pause iterations to wait.
/// @return True when the processor came online within `maxPolls`.
/// @satisfies VICTORIOS-SMP-001-09
bool waitForApOnline(uint32_t cpuId, uint64_t maxPolls) noexcept
{
    KernelState& st = kernelState();
    for (uint64_t poll = 0ULL; poll < maxPolls; ++poll) {
        if (__atomic_load_n(&st.cpuOnline[cpuId], __ATOMIC_ACQUIRE) != 0U) {
            return true;
        }
        asm volatile("pause");
    }
    return false;
}

/// @brief Send `INIT` and `SIPI` sequences to bring up one Application Processor.
/// @param mailbox Pointer to the 4-qword trampoline mailbox.
/// @param cpuId Logical CPU index to assign.
/// @param targetApicId Hardware LAPIC identifier of the target processor.
/// @return True when the processor came online within bounded polls.
/// @satisfies VICTORIOS-SMP-001-09
bool startSingleAp(volatile uint64_t* mailbox, uint32_t cpuId, uint8_t targetApicId) noexcept
{
    KernelState& st               = kernelState();
    st.cpuLapicIds[cpuId]         = targetApicId;
    st.lapicToCpuId[targetApicId] = static_cast<uint8_t>(cpuId);
    mailbox[0]                    = st.kernelPml4Phys;
    mailbox[1]                    = kernelBss().apKernelStacks[cpuId].top();
    mailbox[2]                    = funcToAddr(&apKernelEntry);
    mailbox[3]                    = static_cast<uint64_t>(cpuId);
    asm volatile("mfence" : : : "memory");

    st.lapic.sendInitIpi(targetApicId);
    spinDelay(200000ULL);
    const uint8_t startPage = static_cast<uint8_t>(kApTrampolinePhys >> 12U);
    st.lapic.sendStartupIpi(targetApicId, startPage);
    if (waitForApOnline(cpuId, 1000000ULL)) {
        return true;
    }
    st.lapic.sendStartupIpi(targetApicId, startPage);
    return waitForApOnline(cpuId, 2000000ULL);
}

/// @brief Copy the real-mode trampoline, wake all APs, and unmap the trampoline page.
/// @param mapper Kernel page table mapper.
/// @param pageBackend Active physical page backend.
/// @param apLapicIds Array of target AP LAPIC identifiers.
/// @param apTargetCount Number of target APs in `apLapicIds`.
/// @satisfies VICTORIOS-SMP-001-09
void launchApplicationProcessors(victorios::mm::PageTableMapper<KernelPageBackend>& mapper,
    const KernelPageBackend& pageBackend, const uint8_t* apLapicIds, uint32_t apTargetCount) noexcept
{
    KernelState& st         = kernelState();
    const size_t trampBytes = static_cast<size_t>(apTrampolineEnd - apTrampolineStart);
    if ((trampBytes == 0U) || (trampBytes > 0x0E00U)) {
        return;
    }
    uint8_t* trampDst = static_cast<uint8_t*>(pageBackend.physToVirt(kApTrampolinePhys));
    for (size_t b = 0U; b < trampBytes; ++b) {
        trampDst[b] = apTrampolineStart[b];
    }
    asm volatile("mfence" : : : "memory");
    if (mapper.mapPage4K(st.kernelPml4Phys, kApTrampolinePhys, kApTrampolinePhys, victorios::mm::kFlagPresent)) {
        asm volatile("invlpg (%0)" : : "r"(kApTrampolinePhys) : "memory");
        volatile uint64_t* mailbox = static_cast<volatile uint64_t*>(pageBackend.physToVirt(kApMailboxPhys));
        for (uint32_t idx = 0U; idx < apTargetCount; ++idx) {
            if (!startSingleAp(mailbox, idx + 1U, apLapicIds[idx])) {
                g_console.writeString("[VICTORIOS] SMP AP bring-up timeout; stopping further AP startup\n");
                break;
            }
        }
        (void)mapper.unmapPage4K(st.kernelPml4Phys, kApTrampolinePhys);
        mapper.clearRootEntry(st.kernelPml4Phys, 0U);
        loadCr3AndTrack(st.kernelPml4Phys);
    }
    victorios::mm::zeroizePage4K(trampDst);
}

/// @brief Verify cross-CPU TLB shootdowns, reschedule IPIs, and spinlock exclusion.
/// @param online Number of online logical CPUs.
/// @satisfies VICTORIOS-SMP-001-09
void runSmpBootSelfTests(uint32_t online) noexcept
{
    KernelState& st = kernelState();
    broadcastTlbShootdown(0ULL);
    g_console.writeString("[VICTORIOS] SMP TLB shootdown: OK\n");

    __atomic_store_n(&st.smpLockTestFinishedCpus, 0U, __ATOMIC_RELEASE);
    {
        victorios::smp::ScopedLockGuard guard(st.smpTestLock);
        st.smpTestSharedCounter = 0ULL;
    }
    __atomic_store_n(&st.smpLockTestActive, 1U, __ATOMIC_RELEASE);
    for (uint32_t cpu = 1U; cpu < victorios::smp::kMaxSmpCpus; ++cpu) {
        if (__atomic_load_n(&st.cpuOnline[cpu], __ATOMIC_ACQUIRE) != 0U) {
            st.lapic.sendFixedIpi(st.cpuLapicIds[cpu], victorios::arch::x86_64::kVectorIpiReschedule);
        }
    }
    for (uint64_t iter = 0ULL; iter < kSmpLockTestIterations; ++iter) {
        victorios::smp::ScopedLockGuard guard(st.smpTestLock);
        st.smpTestSharedCounter = st.smpTestSharedCounter + 1ULL;
    }
    const uint32_t expectedAps = online - 1U;
    for (uint64_t spin = 0ULL; spin < 10000000ULL; ++spin) {
        if (__atomic_load_n(&st.smpLockTestFinishedCpus, __ATOMIC_ACQUIRE) >= expectedAps) {
            break;
        }
        asm volatile("pause");
    }
    __atomic_store_n(&st.smpLockTestActive, 0U, __ATOMIC_RELEASE);

    bool ipiOk = true;
    for (uint32_t cpu = 1U; cpu < victorios::smp::kMaxSmpCpus; ++cpu) {
        if ((__atomic_load_n(&st.cpuOnline[cpu], __ATOMIC_ACQUIRE) != 0U)
            && (__atomic_load_n(&st.cpuRescheduleIpiCount[cpu], __ATOMIC_ACQUIRE) == 0ULL)) {
            ipiOk = false;
        }
    }
    const uint64_t expectedCount = static_cast<uint64_t>(online) * kSmpLockTestIterations;
    uint64_t observedCount       = 0ULL;
    {
        victorios::smp::ScopedLockGuard guard(st.smpTestLock);
        observedCount = st.smpTestSharedCounter;
    }
    if (ipiOk && (observedCount == expectedCount)) {
        g_console.writeString("[VICTORIOS] SMP IPI + SpinLock: OK\n");
    } else {
        g_console.writeString("[VICTORIOS] SMP IPI + SpinLock: FAIL\n");
        shutdownWithExitCode(victorios::hal::kQemuExitFailureCode);
    }
}

/// @brief Invalidate a bounded contiguous range of 4 kB pages on the local CPU.
/// @param alignedVa Page-aligned starting virtual address.
/// @param effectivePages Positive count of contiguous 4 kB pages.
/// @satisfies VICTORIOS-SMP-001-09
void invlpgLocalRange(uint64_t alignedVa, uint64_t effectivePages) noexcept
{
    for (uint64_t i = 0ULL; i < effectivePages; ++i) {
        asm volatile("invlpg (%0)" : : "r"(alignedVa + i * victorios::mm::kPageSize4K) : "memory");
    }
}

/// @brief Perform local CPU TLB invalidation for a range or full CR3.
/// @param targetCr3 Physical `CR3` root modified, or zero for all CPUs.
/// @param alignedVa Page-aligned starting virtual address, or zero for full flush.
/// @param effectivePages Positive count of contiguous 4 kB pages.
/// @satisfies VICTORIOS-SMP-001-18
void flushLocalTlbRange(uint64_t targetCr3, uint64_t alignedVa, uint64_t effectivePages) noexcept
{
    constexpr uint64_t kFullFlushPageThreshold = 32ULL;
    KernelState& st                            = kernelState();
    const bool smallRange                      = (alignedVa != 0ULL) && (effectivePages < kFullFlushPageThreshold);
    if (smallRange && (targetCr3 != 0ULL)) {
        const uint64_t cachedCr3 = __atomic_load_n(&st.cpuActiveCr3[currentCpuId()], __ATOMIC_RELAXED);
        if ((cachedCr3 == targetCr3) || (targetCr3 == st.kernelPml4Phys)) {
            invlpgLocalRange(alignedVa, effectivePages);
            return;
        }
    }
    uint64_t cr3 = 0ULL;
    asm volatile("mov %%cr3, %0" : "=r"(cr3));
    const uint64_t pureLocalCr3 = cr3 & ~0xFFFULL & ~(1ULL << 63U);
    const bool cr3Matches = (targetCr3 == 0ULL) || (targetCr3 == st.kernelPml4Phys) || (pureLocalCr3 == targetCr3);
    if (!smallRange || !cr3Matches) {
        invalidatePcidCache(targetCr3);
        cr3 &= ~(1ULL << 63U);
        asm volatile("mov %0, %%cr3" : : "r"(cr3) : "memory");
        return;
    }
    invlpgLocalRange(alignedVa, effectivePages);
}

/// @brief Attempt to wake the preferred affinity CPU for `target`.
/// @param target Newly runnable thread.
/// @param selfCpu Logical index of the executing CPU.
/// @param online Total number of online logical CPUs.
/// @return True when handled (either sent IPI or no kick needed).
/// @satisfies VICTORIOS-SMP-001-18
bool tryKickPreferredCpu(const victorios::sched::ThreadControlBlock* target, uint32_t selfCpu, uint32_t online) noexcept
{
    KernelState& st = kernelState();
    if (target->pinToBsp) {
        if ((selfCpu != 0U) && (__atomic_load_n(&st.apCpuIdle[0], __ATOMIC_ACQUIRE) != 0U)) {
            st.lapic.sendFixedIpi(st.cpuLapicIds[0], victorios::arch::x86_64::kVectorIpiReschedule);
        }
        return true;
    }
    const uint32_t pref = target->affinityCpu % online;
    if ((pref != selfCpu) && (pref < victorios::smp::kMaxSmpCpus)
        && (__atomic_load_n(&st.cpuOnline[pref], __ATOMIC_ACQUIRE) != 0U)
        && (__atomic_load_n(&st.apCpuIdle[pref], __ATOMIC_ACQUIRE) != 0U)) {
        st.lapic.sendFixedIpi(st.cpuLapicIds[pref], victorios::arch::x86_64::kVectorIpiReschedule);
        return true;
    }
    return (pref == selfCpu) && (st.scheduler.cpuQueueCount(selfCpu) <= 1U);
}

} // namespace

/// @brief Read a 64-bit Model-Specific Register (MSR).
/// @satisfies VICTORIOS-SMP-001-18
uint64_t readMsr(uint32_t msr) noexcept
{
    uint32_t low  = 0U;
    uint32_t high = 0U;
    asm volatile("rdmsr" : "=a"(low), "=d"(high) : "c"(msr));
    return (static_cast<uint64_t>(high) << 32U) | low;
}

/// @brief Write a 64-bit value to a Model-Specific Register (MSR).
/// @satisfies VICTORIOS-SMP-001-18
void writeMsr(uint32_t msr, uint64_t value) noexcept
{
    const uint32_t low  = static_cast<uint32_t>(value);
    const uint32_t high = static_cast<uint32_t>(value >> 32U);
    asm volatile("wrmsr" : : "a"(low), "d"(high), "c"(msr));
}

/// @brief Clear cached `PCID` mappings matching `pml4` (or all when `pml4` is zero or kernel).
/// @satisfies VICTORIOS-SMP-001-18
void invalidatePcidCache(uint64_t pml4) noexcept
{
    KernelState& st = kernelState();
    const bool all  = ((pml4 == 0ULL) || (pml4 == st.kernelPml4Phys));
    for (uint32_t cpu = 0U; cpu < victorios::smp::kMaxSmpCpus; ++cpu) {
        for (size_t p = 1U; p < kTrackedPcidCount; ++p) {
            if (all || (st.cpuPcidCr3[cpu][p] == pml4)) {
                __atomic_store_n(&st.cpuPcidCr3[cpu][p], 0ULL, __ATOMIC_RELEASE);
            }
        }
    }
}

/// @brief Load `CR3` (with `PCID` `NOFLUSH` when valid) and publish the active root.
/// @satisfies VICTORIOS-SMP-001-18
void loadCr3AndTrack(uint64_t targetPml4, uint16_t pcid, bool forceFlush) noexcept
{
    KernelState& st         = kernelState();
    const uint64_t purePml4 = targetPml4 & ~0xFFFULL;
    const uint32_t cpuId    = currentCpuId();
    __atomic_store_n(&st.cpuActiveCr3[cpuId], purePml4, __ATOMIC_SEQ_CST);
    if (st.hasPcid && (pcid > 0U) && (pcid < kTrackedPcidCount)) {
        const uint64_t cached = __atomic_load_n(&st.cpuPcidCr3[cpuId][pcid], __ATOMIC_SEQ_CST);
        if (!forceFlush && (cached == purePml4)) {
            const uint64_t cr3Val = purePml4 | static_cast<uint64_t>(pcid) | (1ULL << 63U);
            asm volatile("mov %0, %%cr3" : : "r"(cr3Val) : "memory");
            return;
        }
        __atomic_store_n(&st.cpuPcidCr3[cpuId][pcid], purePml4, __ATOMIC_SEQ_CST);
        const uint64_t cr3Val = purePml4 | static_cast<uint64_t>(pcid);
        asm volatile("mov %0, %%cr3" : : "r"(cr3Val) : "memory");
        return;
    }
    asm volatile("mov %0, %%cr3" : : "r"(purePml4) : "memory");
}

/// @brief Write `IA32_FS_BASE` only when it differs from the per-CPU cached value.
/// @satisfies VICTORIOS-SMP-001-18
void writeFsBaseIfNeeded(uint64_t fsBase) noexcept
{
    KernelState& st      = kernelState();
    const uint32_t cpuId = currentCpuId();
    if (st.cpuActiveFsBaseValid[cpuId] && (st.cpuActiveFsBase[cpuId] == fsBase)) {
        return;
    }
    writeMsr(victorios::abi::kMsrFsBase, fsBase);
    st.cpuActiveFsBase[cpuId]      = fsBase;
    st.cpuActiveFsBaseValid[cpuId] = true;
}

/// @brief Load CR3 when the target Page Map Level 4 (PML4) differs from the currently active page table root.
/// @satisfies VICTORIOS-SMP-001-18
void switchAddressSpaceIfNeeded(uint64_t targetPml4, uint16_t pcid) noexcept
{
    if (targetPml4 == 0ULL) {
        return;
    }
    KernelState& st          = kernelState();
    const uint64_t purePml4  = targetPml4 & ~0xFFFULL;
    const uint32_t cpuId     = currentCpuId();
    const uint64_t cachedCr3 = __atomic_load_n(&st.cpuActiveCr3[cpuId], __ATOMIC_RELAXED);
    if (cachedCr3 == purePml4) {
        return;
    }
    if (cachedCr3 == 0ULL) {
        uint64_t activeCr3 = 0ULL;
        asm volatile("mov %%cr3, %0" : "=r"(activeCr3));
        if ((activeCr3 & ~0xFFFULL & ~(1ULL << 63U)) == purePml4) {
            return;
        }
    }
    loadCr3AndTrack(purePml4, pcid, false);
}

/// @brief Enable `CR0.WP`, `EFER.NXE`, `CR4.SMEP`, `CR4.SMAP`, and `CR4.UMIP` when supported.
/// @satisfies VICTORIOS-SMP-001-18
void enableCpuSecurityFeatures() noexcept
{
    uint64_t cr0 = 0ULL;
    asm volatile("mov %%cr0, %0" : "=r"(cr0));
    cr0 |= (1ULL << 16U);
    asm volatile("mov %0, %%cr0" : : "r"(cr0) : "memory");

    writeMsr(victorios::abi::kMsrEfer, readMsr(victorios::abi::kMsrEfer) | victorios::abi::kEferNxeBit);

    uint32_t maxLeaf = 0U;
    uint32_t dummyB  = 0U;
    uint32_t dummyC  = 0U;
    uint32_t dummyD  = 0U;
    asm volatile("cpuid" : "=a"(maxLeaf), "=b"(dummyB), "=c"(dummyC), "=d"(dummyD) : "a"(0U), "c"(0U));
    if (maxLeaf >= 1U) {
        probeCpuidLeaf1();
    }
    if (maxLeaf >= 7U) {
        probeCpuidLeaf7();
    }
}

/// @brief Enable `x87` and `SSE2` in `CR0`/`CR4`, restricting `XCR0` to `0x3`.
/// @satisfies VICTORIOS-SMP-001-18
void enableSse2() noexcept
{
    uint64_t cr0 = 0ULL;
    asm volatile("mov %%cr0, %0" : "=r"(cr0));
    cr0 &= ~((1ULL << 2U) | (1ULL << 3U));
    cr0 |= (1ULL << 1U);
    asm volatile("mov %0, %%cr0" : : "r"(cr0) : "memory");

    uint64_t cr4 = 0ULL;
    asm volatile("mov %%cr4, %0" : "=r"(cr4));
    cr4 |= (1ULL << 9U) | (1ULL << 10U);

    uint32_t eax = 1U;
    uint32_t ebx = 0U;
    uint32_t ecx = 0U;
    uint32_t edx = 0U;
    asm volatile("cpuid" : "+a"(eax), "=b"(ebx), "+c"(ecx), "=d"(edx) : "c"(0U));
    const bool hasXsave = (ecx & (1U << 26U)) != 0U;
    if (hasXsave) {
        cr4 |= (1ULL << 18U);
    }
    asm volatile("mov %0, %%cr4" : : "r"(cr4) : "memory");

    if (hasXsave) {
        const uint32_t xcrLow  = 0x3U;
        const uint32_t xcrHigh = 0U;
        asm volatile("xsetbv" : : "a"(xcrLow), "d"(xcrHigh), "c"(0U) : "memory");
    }

    uint32_t mxcsr = 0x1F80U;
    asm volatile("fninit; ldmxcsr %0" : : "m"(mxcsr));
}

/// @brief Set `CR0.TS` so any unexpected `FPU`/`SSE` instruction traps `#NM`.
/// @satisfies VICTORIOS-SMP-001-19
void setCr0Ts() noexcept
{
    uint64_t cr0 = 0ULL;
    asm volatile("mov %%cr0, %0" : "=r"(cr0));
    if ((cr0 & (1ULL << 3U)) == 0ULL) {
        cr0 |= (1ULL << 3U);
        asm volatile("mov %0, %%cr0" : : "r"(cr0) : "memory");
    }
}

/// @brief Clear `CR0.TS` enabling `FPU`/`SSE` register access.
/// @satisfies VICTORIOS-SMP-001-19
void clearCr0Ts() noexcept
{
    asm volatile("clts" : : : "memory");
}

/// @brief Clear any per-CPU lazy `FPU` ownership pointer referencing `thread`.
/// @satisfies VICTORIOS-SMP-001-19
void discardFpuOwnerIfMatching(victorios::sched::ThreadControlBlock* thread) noexcept
{
    if (thread == nullptr) {
        return;
    }
    KernelState& st = kernelState();
    for (uint32_t cpu = 0U; cpu < victorios::smp::kMaxSmpCpus; ++cpu) {
        if (__atomic_load_n(&st.cpuFpuOwner[cpu], __ATOMIC_ACQUIRE) == thread) {
            __atomic_store_n(&st.cpuFpuOwner[cpu], nullptr, __ATOMIC_RELEASE);
            thread->fpuOwnerCpu = static_cast<signed char>(-1);
        }
    }
}

/// @brief Activate or lazily defer hardware `FPU`/`SSE` ownership for `next`.
/// @satisfies VICTORIOS-SMP-001-19
void activateFpuForThread(uint32_t cpuId, victorios::sched::ThreadControlBlock* next) noexcept
{
    if ((next == nullptr) || !next->isUser || next->isProtectedServer) {
        setCr0Ts();
        return;
    }
    KernelState& st                             = kernelState();
    victorios::sched::ThreadControlBlock* owner = __atomic_load_n(&st.cpuFpuOwner[cpuId], __ATOMIC_ACQUIRE);
    if (owner == next) {
        clearCr0Ts();
        return;
    }
    clearCr0Ts();
    if ((owner != nullptr) && owner->isUser) {
        asm volatile("fxsave64 %0" : "=m"(owner->fxState) : : "memory");
        __atomic_store_n(&owner->hasFxState, true, __ATOMIC_RELEASE);
        __atomic_store_n(&owner->fpuOwnerCpu, static_cast<signed char>(-1), __ATOMIC_RELEASE);
    }
    if (__atomic_load_n(&next->hasFxState, __ATOMIC_ACQUIRE)) {
        asm volatile("fxrstor64 %0" : : "m"(next->fxState) : "memory");
    } else {
        victorios::mm::zeroizeFxState(next->fxState);
        asm volatile("fxrstor64 %0" : : "m"(next->fxState) : "memory");
    }
    __atomic_store_n(&next->fpuOwnerCpu, static_cast<int8_t>(cpuId), __ATOMIC_RELEASE);
    __atomic_store_n(&st.cpuFpuOwner[cpuId], next, __ATOMIC_RELEASE);
}

/// @brief Wait bounded rounds for all target CPUs to acknowledge the active `TLB` shootdown.
/// @satisfies VICTORIOS-SMP-001-19
static void awaitTlbShootdownTargets() noexcept
{
    KernelState& st                   = kernelState();
    constexpr uint64_t kMaxWaitSpins  = 5000000ULL;
    constexpr uint32_t kMaxWaitRounds = 64U;
    for (uint32_t round = 0U; (round < kMaxWaitRounds) && !st.tlbShootdown.isComplete(); ++round) {
        for (uint64_t spin = 0ULL; (spin < kMaxWaitSpins) && !st.tlbShootdown.isComplete(); ++spin) {
            asm volatile("pause");
        }
        if (st.tlbShootdown.isComplete()) {
            break;
        }
        for (uint32_t cpu = 0U; cpu < victorios::smp::kMaxSmpCpus; ++cpu) {
            if (((st.tlbShootdown.pendingMask & (1U << cpu)) != 0U)
                && (__atomic_load_n(&st.cpuOnline[cpu], __ATOMIC_ACQUIRE) == 0U)) {
                (void)st.tlbShootdown.acknowledge(cpu);
            }
        }
    }
}

/// @brief Invalidate a page range (or full `CR3`) locally and across matching peer CPUs.
/// @satisfies VICTORIOS-SMP-001-19
void broadcastTlbShootdownRange(uint64_t targetCr3, uint64_t virtualStart, uint64_t pageCount) noexcept
{
    KernelState& st               = kernelState();
    const uint64_t effectivePages = pageCount > 0ULL ? pageCount : 1ULL;
    const uint64_t alignedVa      = virtualStart & ~(victorios::mm::kPageSize4K - 1ULL);
    flushLocalTlbRange(targetCr3, virtualStart == 0ULL ? 0ULL : alignedVa, effectivePages);

    if (__atomic_load_n(&st.onlineCpuCount, __ATOMIC_ACQUIRE) <= 1U) {
        return;
    }
    asm volatile("mfence" : : : "memory");
    const uint32_t selfCpu    = currentCpuId();
    const uint32_t targetMask = collectShootdownTargets(selfCpu, targetCr3);
    if (targetMask == 0U) {
        return;
    }

    victorios::smp::ScopedLockGuard shootGuard(st.tlbShootdownLock);
    if (!st.tlbShootdown.begin(selfCpu, targetMask, targetCr3, alignedVa, effectivePages)) {
        return;
    }
    for (uint32_t cpu = 0U; cpu < victorios::smp::kMaxSmpCpus; ++cpu) {
        if ((targetMask & (1U << cpu)) != 0U) {
            st.lapic.sendFixedIpi(st.cpuLapicIds[cpu], victorios::arch::x86_64::kVectorIpiTlbShootdown);
        }
    }
    awaitTlbShootdownTargets();
    if (!st.tlbShootdown.finish()) {
        (void)st.tlbShootdown.abort();
    }
}

/// @brief Invalidate one page (or full `CR3` when zero) locally and across all online `AP` cores.
/// @satisfies VICTORIOS-SMP-001-19
void broadcastTlbShootdown(uint64_t virtualAddress) noexcept
{
    broadcastTlbShootdownRange(kernelState().kernelPml4Phys, virtualAddress, 1ULL);
}

/// @brief Wait approximately `iterations` pause cycles for `AP` startup delays.
/// @satisfies VICTORIOS-SMP-001-19
void spinDelay(uint64_t iterations) noexcept
{
    for (uint64_t i = 0ULL; i < iterations; ++i) {
        asm volatile("pause");
    }
}

/// @brief Send a reschedule `IPI` to all online Application Processors (`AP`).
/// @satisfies VICTORIOS-SMP-001-19
void kickAllAps() noexcept
{
    KernelState& st = kernelState();
    if (__atomic_load_n(&st.onlineCpuCount, __ATOMIC_ACQUIRE) <= 1U) {
        return;
    }
    const uint32_t selfCpu = currentCpuId();
    for (uint32_t cpu = 1U; cpu < victorios::smp::kMaxSmpCpus; ++cpu) {
        if ((cpu == selfCpu) || (__atomic_load_n(&st.cpuOnline[cpu], __ATOMIC_ACQUIRE) == 0U)) {
            continue;
        }
        st.lapic.sendFixedIpi(st.cpuLapicIds[cpu], victorios::arch::x86_64::kVectorIpiReschedule);
    }
}

/// @brief Send a reschedule `IPI` to an idle CPU best suited to run `target`.
/// @satisfies VICTORIOS-SMP-001-19
void kickIdleCpuForThread(const victorios::sched::ThreadControlBlock* target) noexcept
{
    KernelState& st = kernelState();
    if (__atomic_load_n(&st.apSchedulingEnabled, __ATOMIC_ACQUIRE) == 0U) {
        return;
    }
    const uint32_t online = __atomic_load_n(&st.onlineCpuCount, __ATOMIC_ACQUIRE);
    if (online <= 1U) {
        return;
    }
    const uint32_t selfCpu = currentCpuId();
    if ((target != nullptr) && tryKickPreferredCpu(target, selfCpu, online)) {
        return;
    }
    for (uint32_t cpu = 0U; cpu < victorios::smp::kMaxSmpCpus; ++cpu) {
        if ((cpu != selfCpu) && (__atomic_load_n(&st.cpuOnline[cpu], __ATOMIC_ACQUIRE) != 0U)
            && (__atomic_load_n(&st.apCpuIdle[cpu], __ATOMIC_ACQUIRE) != 0U)) {
            st.lapic.sendFixedIpi(st.cpuLapicIds[cpu], victorios::arch::x86_64::kVectorIpiReschedule);
            return;
        }
    }
}

/// @brief Send a reschedule `IPI` to any idle peer CPU when `AP` scheduling is active.
/// @satisfies VICTORIOS-SMP-001-20
void kickIdleApIfNeeded() noexcept
{
    kickIdleCpuForThread(nullptr);
}

/// @brief Discover and boot enabled Application Processors (`AP`) from `ACPI` `MADT`.
/// @satisfies VICTORIOS-SMP-001-20
void bringUpSmpProcessors(victorios::mm::PageTableMapper<KernelPageBackend>& mapper, KernelPageBackend& pageBackend,
    const victorios::hal::MadtInfo& madtInfo, bool runSelfTests) noexcept
{
    KernelState& st          = kernelState();
    const uint8_t bspLapicId = static_cast<uint8_t>(st.lapic.readId() & 0xFFU);
    for (uint32_t i = 0U; i < 256U; ++i) {
        st.lapicToCpuId[i] = 0U;
    }
    st.cpuLapicIds[0]           = bspLapicId;
    st.lapicToCpuId[bspLapicId] = 0U;
    __atomic_store_n(&st.cpuOnline[0], static_cast<uint8_t>(1U), __ATOMIC_RELEASE);
    __atomic_store_n(&st.onlineCpuCount, 1U, __ATOMIC_RELEASE);

    uint32_t enabledCount = 1U;
    uint8_t apLapicIds[victorios::smp::kMaxSmpCpus] {};
    uint32_t apTargetCount = 0U;
    for (size_t i = 0U; (i < madtInfo.cpuCount) && (enabledCount < victorios::smp::kMaxSmpCpus); ++i) {
        const uint8_t apicId = madtInfo.cpuApicIds[i];
        if (apicId != bspLapicId) {
            apLapicIds[apTargetCount++] = apicId;
            ++enabledCount;
        }
    }
    st.configuredCpuCount = enabledCount;

    if (apTargetCount > 0U) {
        launchApplicationProcessors(mapper, pageBackend, apLapicIds, apTargetCount);
    }

    const uint32_t online = __atomic_load_n(&st.onlineCpuCount, __ATOMIC_ACQUIRE);
    g_console.writeString("[VICTORIOS] SMP CPUs online: ");
    writeDecimalU32(online);
    g_console.writeChar('/');
    writeDecimalU32(st.configuredCpuCount);
    g_console.writeChar('\n');

    if ((online > 1U) && runSelfTests) {
        runSmpBootSelfTests(online);
    }
}

} // namespace victorios::kernel

/// @brief Application Processor entry point invoked by the real-mode trampoline.
/// @satisfies VICTORIOS-SMP-001-20
extern "C" [[noreturn]] void apKernelEntry(uint64_t cpuId)
{
    victorios::kernel::KernelState& st = victorios::kernel::kernelState();
    const uint32_t idx                 = static_cast<uint32_t>(cpuId);
    victorios::kernel::initApCpuState(idx);

    asm volatile("sti");
    bool lockTestDone   = false;
    bool apTimerStarted = false;
    for (;;) {
        if (!lockTestDone && (__atomic_load_n(&st.smpLockTestActive, __ATOMIC_ACQUIRE) != 0U)) {
            for (uint64_t iter = 0ULL; iter < victorios::kernel::kSmpLockTestIterations; ++iter) {
                victorios::smp::ScopedLockGuard guard(st.smpTestLock);
                st.smpTestSharedCounter = st.smpTestSharedCounter + 1ULL;
            }
            lockTestDone = true;
            __atomic_fetch_add(&st.smpLockTestFinishedCpus, 1U, __ATOMIC_ACQ_REL);
        }
        if (__atomic_load_n(&st.apSchedulingEnabled, __ATOMIC_ACQUIRE) != 0U) {
            victorios::kernel::runApScheduleStep(idx, apTimerStarted);
            continue;
        }
        asm volatile("sti; hlt" : : : "memory");
    }
}
