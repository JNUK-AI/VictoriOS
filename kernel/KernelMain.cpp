#include "KernelDeclarations.hpp"

/// @brief Non-zero after `CR4.SMAP` is enabled so `Interrupts.S` clears `AC` on entry.
// misra-cpp23-exempt: MISRA-M23-015 (constexpr-cpp23) - assembly ABI symbol
extern "C" uint8_t g_smapEnabled = 0U;

/// @brief Global kernel stack-protector canary seeded from `ChaCha20` entropy during boot.
// misra-cpp23-exempt: MISRA-M23-015 (constexpr-cpp23) - compiler stack-protector ABI
extern "C" uint64_t __stack_chk_guard = 0x595E9FBD94FDA766ULL;

/// @brief Halt the system cleanly when kernel stack-protector canary verification fails.
/// @satisfies POSIX-2024-SEC-001-01
extern "C" [[noreturn]] void __stack_chk_fail(void)
{
    victorios::kernel::g_console.writeString("[VICTORIOS] PANIC: kernel stack smashing detected\n");
    victorios::kernel::shutdownWithExitCode(victorios::hal::kQemuExitFailureCode);
}

namespace victorios::kernel {

/// @brief Return the single mutable `KernelState` instance owned by the microkernel.
/// @satisfies POSIX-2024-SEC-001-01
KernelState& kernelState() noexcept
{
    static KernelState state {};
    return state;
}

/// @brief Return the single zero-initialised `.bss` buffer container owned by the microkernel.
/// @satisfies POSIX-2024-SEC-001-01
KernelBssStorage& kernelBss() noexcept
{
    static KernelBssStorage bss {};
    return bss;
}

/// @brief Log fatal boot diagnostic and shut down QEMU with failure code.
/// @satisfies POSIX-2024-SEC-001-01
[[noreturn]] void failBoot(const char* msg) noexcept
{
    g_console.writeString(msg);
    shutdownWithExitCode(victorios::hal::kQemuExitFailureCode);
}

/// @brief Compute the clamped highest usable physical address within the 64 GB identity map.
/// @param bootInfo Validated boot handoff descriptor.
/// @return Highest usable physical byte address capped at 64 GB.
/// @satisfies POSIX-2024-SEC-001-01
uint64_t computeHighestUsablePhys(const victorios::boot::BootInfo* bootInfo) noexcept
{
    constexpr uint64_t kMaxIdentityMappedPhys = 64ULL * 1024ULL * 1024ULL * 1024ULL;
    uint64_t highestUsable                    = 0ULL;
    for (uint32_t i = 0U; i < bootInfo->regionCount; ++i) {
        const victorios::boot::MemoryRegion& r = bootInfo->regions[i];
        if ((r.kind != victorios::boot::MemoryKind::Usable) || (r.lengthBytes == 0ULL)
            || (r.baseAddress >= kMaxIdentityMappedPhys)) {
            continue;
        }
        const uint64_t maxLen = kMaxIdentityMappedPhys - r.baseAddress;
        const uint64_t end    = r.baseAddress + (r.lengthBytes < maxLen ? r.lengthBytes : maxLen);
        if (end > highestUsable) {
            highestUsable = end;
        }
    }
    return highestUsable;
}

/// @brief Initialise the physical memory allocator and CoW reference count table from `bootInfo`.
/// @param bootInfo Validated boot handoff descriptor.
/// @param pmm PhysicalAllocator instance to initialise.
/// @satisfies POSIX-2024-SEC-001-01
void initPhysicalAllocator(const victorios::boot::BootInfo* bootInfo, victorios::mm::PhysicalAllocator& pmm) noexcept
{
    KernelBssStorage& bss          = kernelBss();
    const uint64_t highestUsable   = computeHighestUsablePhys(bootInfo);
    const size_t discoveredFrames  = static_cast<size_t>(highestUsable / victorios::mm::kFrameSize);
    const size_t neededBitmapBytes = (discoveredFrames + 7U) / 8U;
    victorios::types::Span<uint8_t> bitmapSpan(bss.pmmBitmap, sizeof(bss.pmmBitmap));
    uint64_t bitmapPhys = 0ULL;
    if (neededBitmapBytes > sizeof(bss.pmmBitmap)) {
        bitmapPhys = findUsableMetadataRegion(bootInfo, neededBitmapBytes, 0ULL, 0ULL);
        if (bitmapPhys != 0ULL) {
            bitmapSpan = victorios::types::Span<uint8_t>(
                addrToPtr<uint8_t>(bootInfo->hhdmOffset + bitmapPhys), neededBitmapBytes);
        }
    }
    if (!pmm.initialize(*bootInfo, bitmapSpan, bitmapPhys)) {
        failBoot("[VICTORIOS] PMM: FAIL\n");
    }
    const size_t refCountSlots = pmm.totalFrames();
    victorios::types::Span<uint16_t> refCountSpan(
        bss.pmmRefCounts, sizeof(bss.pmmRefCounts) / sizeof(bss.pmmRefCounts[0]));
    uint64_t refCountsPhys = 0ULL;
    if (refCountSlots > refCountSpan.size()) {
        const uint64_t refBytes = static_cast<uint64_t>(refCountSlots) * sizeof(uint16_t);
        refCountsPhys
            = findUsableMetadataRegion(bootInfo, refBytes, bitmapPhys, bitmapPhys != 0ULL ? neededBitmapBytes : 0ULL);
        if (refCountsPhys != 0ULL) {
            refCountSpan = victorios::types::Span<uint16_t>(
                addrToPtr<uint16_t>(bootInfo->hhdmOffset + refCountsPhys), refCountSlots);
        }
    }
    if (!pmm.attachRefCounts(refCountSpan, refCountsPhys)) {
        failBoot("[VICTORIOS] PMM: FAIL\n");
    }
}

/// @brief Verify PMM allocation/release symmetry and KernelHeap uniqueness.
/// @param pmm Initialised PhysicalAllocator.
/// @param mapper Kernel page table mapper.
/// @param pageBackend Active physical page backend.
/// @satisfies POSIX-2024-SEC-001-01
void verifyPmmAndHeap(victorios::mm::PhysicalAllocator& pmm, victorios::mm::PageTableMapper<KernelPageBackend>& mapper,
    KernelPageBackend& pageBackend) noexcept
{
    const size_t freeBeforeTest = pmm.freeFrames();
    {
        victorios::types::OwnedResource<uint64_t, KernelPmmFrameDeleter, 0ULL> testFrame(
            pmm.allocateFrame(), KernelPmmFrameDeleter { &pmm });
        if (!testFrame) {
            failBoot("[VICTORIOS] PMM: FAIL\n");
        }
    }
    if (pmm.freeFrames() != freeBeforeTest) {
        failBoot("[VICTORIOS] PMM: FAIL\n");
    }
    g_console.writeString("[VICTORIOS] PMM: OK\n");

    KernelHeapProvider heapProvider {
        .mapper   = victorios::types::NotNull<victorios::mm::PageTableMapper<KernelPageBackend>*>(mapper),
        .backend  = victorios::types::NotNull<KernelPageBackend*>(pageBackend),
        .pml4Phys = kernelState().kernelPml4Phys,
    };
    victorios::mm::KernelHeap<KernelHeapProvider> heap(heapProvider);
    if (!heap.initialize(victorios::mm::kKernelHeapBase, kMaxHeapPages)) {
        failBoot("[VICTORIOS] Heap: FAIL\n");
    }
    {
        auto heapWord = heap.createUnique<uint64_t>(0xCAFEBABE12345678ULL);
        if (!heapWord || (*heapWord != 0xCAFEBABE12345678ULL)) {
            failBoot("[VICTORIOS] Heap: FAIL\n");
        }
    }
    if (heap.usedBytes() != 0U) {
        failBoot("[VICTORIOS] Heap: FAIL\n");
    }
    g_console.writeString("[VICTORIOS] Heap: OK\n");
}

/// @brief Populate the 256-entry IDT with IST assignments and verify `int3`.
/// @satisfies POSIX-2024-SEC-001-01
void initAndVerifyIdt() noexcept
{
    KernelState& st = kernelState();
    for (size_t i = 0U; i < victorios::arch::x86_64::kIdtEntryCount; ++i) {
        uint8_t ist = 0U;
        if (i == victorios::arch::x86_64::kVectorDoubleFault) {
            ist = 1U;
        } else if (i == victorios::arch::x86_64::kVectorNmi) {
            ist = 2U;
        } else if (i == victorios::arch::x86_64::kVectorMachineCheck) {
            ist = 3U;
        } else if (i == victorios::arch::x86_64::kVectorDebug) {
            ist = 4U;
        }
        // else: intentionally unhandled
        const uint8_t attr = (i == victorios::arch::x86_64::kVectorBreakpoint)
            ? victorios::arch::x86_64::kIdtAttrUserInterruptGate
            : victorios::arch::x86_64::kIdtAttrInterruptGate;
        st.idt.setGate(
            static_cast<uint8_t>(i), isrStubTable[i], victorios::arch::x86_64::kSelectorKernelCode, attr, ist);
    }
    const victorios::arch::x86_64::IdtDescriptor idtr = st.idt.descriptor();
    loadIdt(&idtr);
    asm volatile("int3");
    if (st.breakpointCount != 1ULL) {
        failBoot("[VICTORIOS] IDT int3: FAIL\n");
    }
    g_console.writeString("[VICTORIOS] IDT int3: OK\n");
}

/// @brief Initialise BSP GDT, TSS, per-CPU GS state, and the 256-entry IDT, then verify `int3`.
/// @satisfies POSIX-2024-SEC-001-01
void initBspDescriptorsAndIdt() noexcept
{
    KernelState& st                   = kernelState();
    KernelBssStorage& bss             = kernelBss();
    st.bootstrapThread.tid            = 1ULL;
    st.bootstrapThread.kernelStackTop = bss.bootstrapRsp0Stack.top();
    st.bootstrapThread.pml4Physical   = st.kernelPml4Phys;

    st.cpuTss[0].rsp0      = st.bootstrapThread.kernelStackTop;
    st.cpuTss[0].ist1      = bss.cpuIst1Stacks[0].top();
    st.cpuTss[0].ist2      = bss.cpuIst2Stacks[0].top();
    st.cpuTss[0].ist3      = bss.cpuIst3Stacks[0].top();
    st.cpuTss[0].ist4      = bss.cpuIst4Stacks[0].top();
    st.cpuTss[0].iomapBase = static_cast<unsigned short>(sizeof(victorios::arch::x86_64::Tss64));
    st.cpuGdt[0].initialize(ptrToAddr(&st.cpuTss[0]));
    const victorios::arch::x86_64::GdtDescriptor gdtr = st.cpuGdt[0].descriptor();
    loadGdtAndTss(&gdtr, victorios::arch::x86_64::kSelectorTss);
    st.perCpu[0].cpuId = 0ULL;
    __atomic_store_n(&st.cpuActiveCr3[0], st.kernelPml4Phys, __ATOMIC_SEQ_CST);
    st.cpuActiveFsBaseValid[0] = false;
    __atomic_store_n(&st.cpuFpuOwner[0], nullptr, __ATOMIC_RELEASE);
    for (size_t p = 1U; p < kTrackedPcidCount; ++p) {
        __atomic_store_n(&st.cpuPcidCr3[0][p], 0ULL, __ATOMIC_RELEASE);
    }
    writeMsr(victorios::abi::kMsrGsBase, ptrToAddr(&st.perCpu[0]));
    writeMsr(victorios::abi::kMsrKernelGsBase, 0ULL);
    initAndVerifyIdt();
}

/// @brief Map and initialise discovered `IOAPIC` controllers inside `st.ioApic`.
/// @param mapper Active kernel page table mapper.
/// @param madtParsed True when `ACPI` `MADT` parsing succeeded.
/// @param madtInfo Parsed `ACPI` `MADT` controller inventory.
/// @satisfies VICTORIOS-SMP-001-24
void initIoApicRouter(victorios::mm::PageTableMapper<KernelPageBackend>& mapper, bool madtParsed,
    const victorios::hal::MadtInfo& madtInfo) noexcept
{
    KernelState& st               = kernelState();
    constexpr uint64_t kMmioFlags = victorios::mm::kFlagWritable | victorios::mm::kFlagCacheDisable
        | victorios::mm::kFlagWriteThrough | victorios::mm::kFlagNoExecute;
    const size_t ioApicTotal = (madtParsed && (madtInfo.ioApicCount > 0U)) ? madtInfo.ioApicCount : 1U;
    st.ioApic.reset();
    for (size_t idx = 0U; (idx < ioApicTotal) && (idx < victorios::hal::kMaxRoutedIoApics); ++idx) {
        const bool hasMadt           = madtParsed && (idx < madtInfo.ioApicCount);
        const uint64_t ioApicPhys    = hasMadt ? madtInfo.ioApics[idx].mmioAddress : victorios::hal::kIoApicDefaultPhys;
        const uint32_t ioApicGsiBase = hasMadt ? madtInfo.ioApics[idx].gsiBase : 0U;
        const uint64_t slotOffset    = (idx == 0U) ? 1ULL : (6ULL + idx);
        const uint64_t ioApicVirt    = victorios::mm::kMmioRemapBase + (slotOffset * victorios::mm::kPageSize4K);
        if (mapper.mapPage4K(st.kernelPml4Phys, ioApicVirt, ioApicPhys, kMmioFlags)) {
            asm volatile("invlpg (%0)" : : "r"(ioApicVirt) : "memory");
            (void)st.ioApic.addController(static_cast<uintptr_t>(ioApicVirt), ioApicGsiBase);
        }
    }
    if ((st.ioApic.controllerCount() > 0U) && (st.ioApic.totalPins() >= 16U)) {
        st.ioApicReady = true;
        g_console.writeString("[VICTORIOS] IOAPIC: OK\n");
    }
}

/// @brief Map and initialise the Local `APIC` timer and all discovered `IOAPIC` controllers.
/// @param bootInfo Boot metadata passed from the UEFI bootloader.
/// @param mapper Active kernel page table mapper.
/// @param outMadtInfo Output `ACPI` `MADT` inventory populated during initialisation.
/// @satisfies POSIX-2024-SEC-001-01
void initLapicAndIoApic(const victorios::boot::BootInfo* bootInfo,
    victorios::mm::PageTableMapper<KernelPageBackend>& mapper, victorios::hal::MadtInfo& outMadtInfo) noexcept
{
    KernelState& st               = kernelState();
    constexpr uint64_t kMmioFlags = victorios::mm::kFlagWritable | victorios::mm::kFlagCacheDisable
        | victorios::mm::kFlagWriteThrough | victorios::mm::kFlagNoExecute;
    victorios::hal::maskLegacyPic<victorios::hal::X86PortIo>();
    uint64_t apicMsr = readMsr(victorios::hal::kApicBaseMsr);
    if ((apicMsr & victorios::hal::kApicBaseEnableBit) == 0ULL) {
        apicMsr |= victorios::hal::kApicBaseEnableBit;
        writeMsr(victorios::hal::kApicBaseMsr, apicMsr);
    }
    const uint64_t lapicPhys = apicMsr & victorios::mm::kPageAddressMask;
    if (!mapper.mapPage4K(st.kernelPml4Phys, victorios::mm::kMmioRemapBase, lapicPhys, kMmioFlags)) {
        failBoot("[VICTORIOS] LAPIC timer: FAIL\n");
    }
    asm volatile("invlpg (%0)" : : "r"(victorios::mm::kMmioRemapBase) : "memory");
    st.lapic = victorios::hal::LocalApic<victorios::hal::VolatileMmio>(
        static_cast<uintptr_t>(victorios::mm::kMmioRemapBase));
    st.lapic.initialize(victorios::arch::x86_64::kVectorSpurious);
    st.lapic.startPeriodicTimer(victorios::arch::x86_64::kVectorTimer, kInitialTimerCount);

    asm volatile("sti");
    while (st.timerTicks < kRequiredTimerTicks) {
        asm volatile("hlt");
    }
    asm volatile("cli");
    g_console.writeString("[VICTORIOS] LAPIC timer: OK\n");

    const bool madtParsed
        = victorios::hal::AcpiMadtParser<KernelPhysReader>::parse(bootInfo->acpiRsdpPhysical, outMadtInfo);
    initIoApicRouter(mapper, madtParsed, outMadtInfo);
}

/// @brief Execute the Milestone 3 preemptive worker self-test.
/// @satisfies VICTORIOS-SMP-001-06
void runM3PreemptSelfTest() noexcept
{
    KernelState& st       = kernelState();
    KernelBssStorage& bss = kernelBss();
    if (!st.scheduler.initialize(&st.bootstrapThread)) {
        failBoot("[VICTORIOS] Preempt: FAIL\n");
    }
    st.workerAThread.tid            = 2ULL;
    st.workerAThread.kernelStackTop = bss.workerAStack.top();
    st.workerAThread.pml4Physical   = st.kernelPml4Phys;
    st.workerAThread.savedRsp       = victorios::sched::prepareKernelThreadStack(
        st.workerAThread.kernelStackTop, funcToAddr(&kernelThreadTrampoline), funcToAddr(&workerThreadEntry), 0ULL);
    st.workerBThread.tid            = 3ULL;
    st.workerBThread.kernelStackTop = bss.workerBStack.top();
    st.workerBThread.pml4Physical   = st.kernelPml4Phys;
    st.workerBThread.savedRsp       = victorios::sched::prepareKernelThreadStack(
        st.workerBThread.kernelStackTop, funcToAddr(&kernelThreadTrampoline), funcToAddr(&workerThreadEntry), 1ULL);
    if (!st.scheduler.addThread(&st.workerAThread) || !st.scheduler.addThread(&st.workerBThread)) {
        failBoot("[VICTORIOS] Preempt: FAIL\n");
    }
    st.preemptEnabled = true;
    asm volatile("sti");
    while ((st.workerACount < kRequiredWorkerIterations) || (st.workerBCount < kRequiredWorkerIterations)
        || (st.workerAThread.state != victorios::sched::ThreadState::Exited)
        || (st.workerBThread.state != victorios::sched::ThreadState::Exited)) {
        asm volatile("hlt");
    }
    asm volatile("cli");
    st.preemptEnabled = false;
    g_console.writeString("[VICTORIOS] Preempt: OK\n");
}

/// @brief Run Milestone 3 Ring-3 transition self-test.
/// @satisfies VICTORIOS-SMP-001-06
void runM3Ring3SelfTest(victorios::mm::UserAddressSpace<KernelPageBackend>& userSpace) noexcept
{
    KernelState& st         = kernelState();
    const uint64_t userPml4 = userSpace.create(st.kernelPml4Phys);
    const size_t smokeBytes = static_cast<size_t>(userSmokeEnd - userSmokeStart);
    const victorios::types::Span<const uint8_t> smokeSpan(userSmokeStart, smokeBytes);
    if ((userPml4 == 0ULL) || !userSpace.mapUserCode(userPml4, victorios::mm::kUserCodeBase, smokeSpan)
        || !userSpace.mapUserStack(userPml4, victorios::mm::kUserStackTop, 2U)) {
        failBoot("[VICTORIOS] Ring-3 exit: FAIL\n");
    }
    st.userThread.tid            = 4ULL;
    st.userThread.isUser         = true;
    st.userThread.pml4Physical   = userPml4;
    st.userThread.userEntry      = victorios::mm::kUserCodeBase;
    st.userThread.userStackTop   = victorios::mm::kUserStackTop;
    st.userThread.kernelStackTop = kernelBss().userKernelStack.top();
    st.userThread.savedRsp       = victorios::sched::prepareKernelThreadStack(st.userThread.kernelStackTop,
        funcToAddr(&kernelThreadTrampoline), funcToAddr(&userThreadEntry), ptrToAddr(&st.userThread));
    if (!st.scheduler.initialize(&st.bootstrapThread) || !st.scheduler.addThread(&st.userThread)) {
        failBoot("[VICTORIOS] Ring-3 exit: FAIL\n");
    }
    if (st.scheduler.scheduleNext() != &st.userThread) {
        failBoot("[VICTORIOS] Ring-3 exit: FAIL\n");
    }
    switchToThread(&st.bootstrapThread, &st.userThread);
    if (!st.userExited || (st.userExitCode != 0LL)) {
        failBoot("[VICTORIOS] Ring-3 exit: FAIL\n");
    }
    g_console.writeString("[VICTORIOS] Ring-3 exit: OK\n");
    g_console.writeString("[VICTORIOS] M3 self-test PASS\n");
}

/// @brief Initialise the Milestone 4 endpoint and capability nodes for `init.elf` and `client.elf`.
/// @satisfies VICTORIOS-SMP-001-06
void setupM4Capabilities() noexcept
{
    KernelState& st = kernelState();
    uint64_t m4EpId = 0ULL;
    if (st.objectTable.createEndpoint(m4EpId) == nullptr) {
        failBoot("[VICTORIOS] M4 ep: FAIL\n");
    }
    const victorios::ipc::Capability rootEpCap {
        .kind     = victorios::ipc::CapabilityKind::Endpoint,
        .rights   = victorios::ipc::CapabilityRights { victorios::ipc::kRightAll },
        .objectId = m4EpId,
        .badge    = 0ULL,
    };
    const bool capsOk = st.initCNode.insert(1U, rootEpCap)
        && st.clientCNode.mint(1U, st.initCNode, 1U, victorios::ipc::kRightWrite, 0x10ULL)
        && st.clientCNode.mint(2U, st.initCNode, 1U, victorios::ipc::kRightRead, 0x20ULL);
    if (!capsOk) {
        failBoot("[VICTORIOS] M4 caps: FAIL\n");
    }
}

/// @brief Run Milestone 4 initial server capability self-test.
/// @satisfies VICTORIOS-SMP-001-06
void runM4SelfTest(victorios::mm::UserAddressSpace<KernelPageBackend>& userSpace,
    const victorios::boot::BootModule* initMod, const victorios::boot::BootModule* clientMod) noexcept
{
    KernelState& st       = kernelState();
    KernelBssStorage& bss = kernelBss();
    setupM4Capabilities();
    const UserModuleInitSpec initSpec { 5ULL, st.kernelPml4Phys, initMod, &st.initCNode, bss.initKernelStack.top() };
    const UserModuleInitSpec cliSpec { 6ULL, st.kernelPml4Phys, clientMod, &st.clientCNode,
        bss.clientKernelStack.top() };
    if (!initUserModuleThread(st.initThread, userSpace, initSpec)
        || !initUserModuleThread(st.clientThread, userSpace, cliSpec)) {
        failBoot("[VICTORIOS] M4 ELF64: FAIL\n");
    }
    st.initThread.isProtectedServer = true;
    st.initThread.pinToBsp          = true;
    st.initThread.schedPolicy       = victorios::sched::kSchedRr;
    st.initThread.schedPriority     = victorios::sched::kSchedPriorityMax;

    const bool schedReady = st.scheduler.initialize(&st.bootstrapThread) && st.scheduler.addThread(&st.initThread)
        && st.scheduler.addThread(&st.clientThread);
    victorios::sched::ThreadControlBlock* m4First = schedReady ? st.scheduler.scheduleNext() : nullptr;
    if ((m4First == nullptr) || (m4First == &st.bootstrapThread)) {
        failBoot("[VICTORIOS] M4 sched: FAIL\n");
    }
    switchToThread(&st.bootstrapThread, m4First);
    const bool exitedCleanly = (st.initThread.state == victorios::sched::ThreadState::Exited)
        && (st.initThread.exitCode == 0LL) && (st.clientThread.state == victorios::sched::ThreadState::Exited)
        && (st.clientThread.exitCode == 0LL);
    if (!exitedCleanly) {
        failBoot("[VICTORIOS] M4 self-test FAIL\n");
    }
    g_console.writeString("[VICTORIOS] M4 self-test PASS\n");
}

/// @brief Configure IOAPIC routing for the probed Intel e1000 NIC when IOAPIC is ready.
/// @param nicLoc Probed PCI device location for the e1000 NIC.
/// @satisfies VICTORIOS-SMP-001-06
void routeE1000IoApicIrq(const victorios::hal::PciDeviceLocation& nicLoc) noexcept
{
    KernelState& st = kernelState();
    if (!st.ioApicReady) {
        return;
    }
    const uint32_t pciPin  = nicLoc.irqPin > 0U ? static_cast<uint32_t>(nicLoc.irqPin - 1U) : 0U;
    const uint32_t candGsi = ((nicLoc.irqLine > 0U) && (nicLoc.irqLine < victorios::arch::x86_64::kMaxIoApicIrqs))
        ? static_cast<uint32_t>(nicLoc.irqLine)
        : (16U + ((static_cast<uint32_t>(nicLoc.device) + pciPin) & 3U));
    if (!st.ioApic.ownsGsi(candGsi) || (candGsi >= victorios::arch::x86_64::kMaxIoApicIrqs)) {
        return;
    }
    const uint8_t vec = static_cast<uint8_t>(victorios::arch::x86_64::kVectorIrqBase + candGsi);
    const victorios::hal::IoApicRouteConfig nicRoute { vec, static_cast<uint8_t>(st.lapic.readId()), false, true,
        true };
    if (st.ioApic.routeGsi(candGsi, nicRoute)) {
        st.nicIrqGsi = candGsi;
    }
}

/// @brief Free contiguous 4 kB physical frames allocated for a failed `DMA` probe.
/// @param pageBackend Active physical page backend.
/// @param dmaPhys Base physical address of the contiguous allocation.
/// @param pageCount Number of contiguous 4 kB frames to release.
/// @satisfies VICTORIOS-SMP-001-06
void freeContiguousDmaFrames(KernelPageBackend& pageBackend, uint64_t dmaPhys, size_t pageCount) noexcept
{
    for (size_t i = 0U; i < pageCount; ++i) {
        (void)pageBackend.freeFrame(dmaPhys + (static_cast<uint64_t>(i) * victorios::mm::kPageSize4K));
    }
}

/// @brief Probe PCI for Intel e1000 NIC, allocate DMA, attach VT-d, and route IOAPIC IRQ.
/// @param pageBackend Active physical page backend.
/// @param vtdTables Active Intel VT-d domain table.
/// @param requireVtd True when hardware `DMAR` units were detected and translation is mandatory.
/// @param vtdReady In/out flag tracking VT-d table validity.
/// @satisfies VICTORIOS-SMP-001-06
void probeE1000Nic(KernelPageBackend& pageBackend, victorios::hal::VtdDomainTable<KernelPageBackend>& vtdTables,
    bool requireVtd, bool& vtdReady) noexcept
{
    if (requireVtd && !vtdReady) {
        return;
    }
    KernelState& st = kernelState();
    victorios::hal::PciDeviceLocation nicLoc {};
    if (!victorios::hal::PciConfigSpace<victorios::hal::X86PortIo>::findDeviceAllBuses(
            victorios::hal::kE1000VendorId, victorios::hal::kE1000DeviceId, nicLoc)
        || (nicLoc.bar0 == 0ULL)) {
        return;
    }
    const uint64_t dmaPhys = pageBackend.allocator->allocateContiguousFrames(victorios::hal::kE1000DmaPages);
    if (dmaPhys == 0ULL) {
        return;
    }
    const uint64_t dmaBytes = static_cast<uint64_t>(victorios::hal::kE1000DmaPages) * victorios::mm::kPageSize4K;
    memset(pageBackend.physToVirt(dmaPhys), 0, dmaBytes);
    if (vtdReady) {
        uint64_t nicSlpt = 0ULL;
        if (!vtdTables.createDomain(1U, nicSlpt)
            || !vtdTables.mapDmaRange(nicSlpt, dmaPhys, dmaPhys, victorios::hal::kE1000DmaPages, true)
            || !vtdTables.attachDevice(nicLoc.bus, nicLoc.device, nicLoc.function, 1U, nicSlpt)) {
            vtdReady = false;
            freeContiguousDmaFrames(pageBackend, dmaPhys, victorios::hal::kE1000DmaPages);
            return;
        }
    }
    if (!st.objectTable.registerFrame(nicLoc.bar0, victorios::hal::kE1000MmioSize, st.nicMmioFrameId, true)
        || !st.objectTable.registerFrame(dmaPhys, dmaBytes, st.nicDmaFrameId, false)) {
        st.nicMmioFrameId = 0ULL;
        st.nicDmaFrameId  = 0ULL;
        freeContiguousDmaFrames(pageBackend, dmaPhys, victorios::hal::kE1000DmaPages);
        return;
    }
    victorios::hal::PciConfigSpace<victorios::hal::X86PortIo>::enableBusMasterAndMemory(
        nicLoc.bus, nicLoc.device, nicLoc.function);
    routeE1000IoApicIrq(nicLoc);
    g_console.writeString("[VICTORIOS] PCI e1000: OK\n");
}

/// @brief Probe PCI for AHCI SATA controller, allocate DMA, and attach VT-d domain.
/// @param pageBackend Active physical page backend.
/// @param vtdTables Active Intel VT-d domain table.
/// @param requireVtd True when hardware `DMAR` units were detected and translation is mandatory.
/// @param vtdReady In/out flag tracking VT-d table validity.
/// @satisfies VICTORIOS-SMP-001-06
void probeAhciController(KernelPageBackend& pageBackend, victorios::hal::VtdDomainTable<KernelPageBackend>& vtdTables,
    bool requireVtd, bool& vtdReady) noexcept
{
    if (requireVtd && !vtdReady) {
        return;
    }
    KernelState& st = kernelState();
    victorios::hal::PciDeviceLocation ahciLoc {};
    if (!victorios::hal::PciConfigSpace<victorios::hal::X86PortIo>::findDeviceByClassAllBuses(
            victorios::hal::kPciClassStorage, victorios::hal::kPciSubclassSata, victorios::hal::kPciProgIfAhci, ahciLoc)
        || (ahciLoc.bar5 == 0ULL)) {
        return;
    }
    const uint64_t dmaPhys = pageBackend.allocator->allocateContiguousFrames(victorios::hal::kAhciDmaPages);
    if (dmaPhys == 0ULL) {
        return;
    }
    const uint64_t dmaBytes = static_cast<uint64_t>(victorios::hal::kAhciDmaPages) * victorios::mm::kPageSize4K;
    memset(pageBackend.physToVirt(dmaPhys), 0, dmaBytes);
    if (vtdReady) {
        uint64_t blkSlpt = 0ULL;
        if (!vtdTables.createDomain(2U, blkSlpt)
            || !vtdTables.mapDmaRange(blkSlpt, dmaPhys, dmaPhys, victorios::hal::kAhciDmaPages, true)
            || !vtdTables.attachDevice(ahciLoc.bus, ahciLoc.device, ahciLoc.function, 2U, blkSlpt)) {
            vtdReady = false;
            freeContiguousDmaFrames(pageBackend, dmaPhys, victorios::hal::kAhciDmaPages);
            return;
        }
    }
    if (!st.objectTable.registerFrame(ahciLoc.bar5, victorios::hal::kAhciMmioSize, st.blkMmioFrameId, true)
        || !st.objectTable.registerFrame(dmaPhys, dmaBytes, st.blkDmaFrameId, false)) {
        st.blkMmioFrameId = 0ULL;
        st.blkDmaFrameId  = 0ULL;
        freeContiguousDmaFrames(pageBackend, dmaPhys, victorios::hal::kAhciDmaPages);
        return;
    }
    victorios::hal::PciConfigSpace<victorios::hal::X86PortIo>::enableBusMasterAndMemory(
        ahciLoc.bus, ahciLoc.device, ahciLoc.function);
    g_console.writeString("[VICTORIOS] PCI AHCI: OK\n");
}

/// @brief Map and probe all discovered Intel VT-d `DRHD` units and initialise `vtdTables`.
/// @param dmarInfo Parsed `ACPI` `DMAR` structure.
/// @param mapper Kernel page table mapper.
/// @param vtdTables Domain table controller to initialise.
/// @return True when every unit mapped, probed, and initialised cleanly.
/// @satisfies VICTORIOS-SMP-001-06
bool mapAndProbeDmarUnits(const victorios::hal::DmarInfo& dmarInfo,
    victorios::mm::PageTableMapper<KernelPageBackend>& mapper,
    victorios::hal::VtdDomainTable<KernelPageBackend>& vtdTables) noexcept
{
    KernelState& st               = kernelState();
    constexpr uint64_t kMmioFlags = victorios::mm::kFlagWritable | victorios::mm::kFlagCacheDisable
        | victorios::mm::kFlagWriteThrough | victorios::mm::kFlagNoExecute;
    st.iommuCount = 0U;
    for (size_t u = 0U; (u < dmarInfo.unitCount) && (u < victorios::hal::kMaxDmarUnits); ++u) {
        const uint64_t iommuVirt = victorios::mm::kMmioRemapBase + ((2ULL + u) * victorios::mm::kPageSize4K);
        if (!mapper.mapPage4K(st.kernelPml4Phys, iommuVirt, dmarInfo.units[u].registerBase, kMmioFlags)) {
            return false;
        }
        asm volatile("invlpg (%0)" : : "r"(iommuVirt) : "memory");
        if (!st.iommus[u].probe(static_cast<uintptr_t>(iommuVirt))) {
            return false;
        }
        ++st.iommuCount;
    }
    return (st.iommuCount > 0U) && vtdTables.initialize(st.iommus[0].addressWidthCode());
}

/// @brief Latch `rootPhys`, invalidate globally, and enable translation on every probed `DRHD` unit.
/// @param rootPhys Physical address of the VT-d root table.
/// @satisfies VICTORIOS-SMP-001-06
void enableAllDmarUnits(uint64_t rootPhys) noexcept
{
    KernelState& st  = kernelState();
    st.iommuRootPhys = rootPhys;
    for (size_t u = 0U; u < st.iommuCount; ++u) {
        if (!st.iommus[u].setRootTable(st.iommuRootPhys) || !st.iommus[u].invalidateGlobal()
            || !st.iommus[u].enableTranslation() || st.iommus[u].hasPendingFault()) {
            return;
        }
    }
    st.iommuReady = true;
    g_console.writeString("[VICTORIOS] IOMMU VT-d: OK\n");
}

/// @brief Register validated `GOP` linear framebuffer `MMIO` and read-only metadata frames for `drv.elf`.
/// @param bootInfo Validated boot descriptor supplied by `BOOTX64.EFI`.
/// @param pageBackend Active physical page allocator backend.
/// @satisfies VICTORIOS-VTY-002-02
void initFramebufferCapabilities(const victorios::boot::BootInfo* bootInfo, KernelPageBackend& pageBackend) noexcept
{
    if ((bootInfo == nullptr) || !bootInfo->hasFramebuffer()) {
        return;
    }
    KernelState& st         = kernelState();
    const uint64_t infoPhys = pageBackend.allocateZeroedFrame();
    if (infoPhys == 0ULL) {
        return;
    }
    void* const infoVirt = pageBackend.physToVirt(infoPhys);
    if (infoVirt == nullptr) {
        (void)pageBackend.freeFrame(infoPhys);
        return;
    }
    *static_cast<victorios::boot::FramebufferInfo*>(infoVirt) = bootInfo->framebuffer;
    const bool ok                                             = st.objectTable.registerFrame(
                                                                    bootInfo->framebuffer.physicalBase, bootInfo->framebuffer.sizeBytes, st.fbMmioFrameId, true)
        && st.objectTable.registerFrame(infoPhys, victorios::mm::kPageSize4K, st.fbInfoFrameId, false);
    if (!ok) {
        st.fbMmioFrameId = 0ULL;
        st.fbInfoFrameId = 0ULL;
        (void)pageBackend.freeFrame(infoPhys);
        return;
    }
    g_console.writeString("[VICTORIOS] GOP framebuffer: OK\n");
}

/// @brief Probe PCI network/storage devices and initialise `IOMMU` domains.
/// @satisfies VICTORIOS-VTY-002-02
void probeHardwareAndIommu(const victorios::boot::BootInfo* bootInfo,
    victorios::mm::PageTableMapper<KernelPageBackend>& mapper, KernelPageBackend& pageBackend) noexcept
{
    KernelState& st  = kernelState();
    int64_t rtcEpoch = 0LL;
    if (victorios::hal::CmosRtc<victorios::hal::X86PortIo>::readEpochSeconds(rtcEpoch)) {
        setKernelRealtime(rtcEpoch, 0LL);
        g_console.writeString("[VICTORIOS] CMOS RTC: OK\n");
    }
    initFramebufferCapabilities(bootInfo, pageBackend);
    victorios::hal::DmarInfo dmarInfo {};
    victorios::hal::VtdDomainTable<KernelPageBackend> vtdTables(pageBackend);
    bool requireVtd = false;
    bool vtdReady   = false;
    st.iommuCount   = 0U;
    if (victorios::hal::AcpiDmarParser<KernelPhysReader>::parse(bootInfo->acpiRsdpPhysical, dmarInfo)
        && (dmarInfo.unitCount > 0U)) {
        requireVtd = true;
        vtdReady   = mapAndProbeDmarUnits(dmarInfo, mapper, vtdTables);
    }
    probeE1000Nic(pageBackend, vtdTables, requireVtd, vtdReady);
    probeAhciController(pageBackend, vtdTables, requireVtd, vtdReady);
    if (vtdReady && (st.iommuCount > 0U)) {
        enableAllDmarUnits(vtdTables.rootTablePhys());
    }
}

/// @brief Validate `bootInfo` and print early boot banner and address metadata.
/// @param bootInfo Boot descriptor handed off by the UEFI bootloader.
/// @satisfies VICTORIOS-VTY-002-02
void logAndValidateBootInfo(const victorios::boot::BootInfo* bootInfo) noexcept
{
    g_console.initialize();
    g_console.writeString("[VICTORIOS] Microkernel booted\n");
    if ((bootInfo == nullptr) || !bootInfo->isValid()) {
        g_console.writeString("BootInfo: invalid\n");
        failBoot("[VICTORIOS] M3 self-test FAIL\n");
    }
    g_console.writeString("BootInfo: valid\nKernelVirtBase: ");
    g_console.writeHex(bootInfo->kernelVirtualBase);
    g_console.writeString("\nHhdmOffset: ");
    g_console.writeHex(bootInfo->hhdmOffset);
    g_console.writeString("\nPml4Phys: ");
    g_console.writeHex(bootInfo->pml4PhysicalBase);
    g_console.writeString("\n");
}

/// @brief Reserve dynamic `ExecImage` staging frames from free boot memory with `4 MB` fallback.
/// @param pmm Initialised `PhysicalAllocator`.
/// @param pageBackend Active physical page backend translating physical addresses into `HHDM`.
/// @satisfies VICTORIOS-VTY-002-02
void initExecStagingBuffer(victorios::mm::PhysicalAllocator& pmm, KernelPageBackend& pageBackend) noexcept
{
    KernelState& st            = kernelState();
    st.execStagingPtr          = kernelBss().execElfBuf;
    st.execStagingCap          = victorios::abi::kFallbackExecImageBytes;
    const uint64_t freeBytes   = static_cast<uint64_t>(pmm.freeFrames()) * victorios::mm::kPageSize4K;
    const uint64_t targetBytes = victorios::elf::selectExecStagingBytes(freeBytes);
    if (targetBytes <= victorios::abi::kFallbackExecImageBytes) {
        return;
    }
    const size_t frameCount = static_cast<size_t>(targetBytes / victorios::mm::kPageSize4K);
    const uint64_t phys     = pmm.allocateContiguousFrames(frameCount);
    if (phys == 0ULL) {
        return;
    }
    void* const virt = pageBackend.physToVirt(phys);
    if (virt == nullptr) {
        freeContiguousDmaFrames(pageBackend, phys, frameCount);
        return;
    }
    st.execStagingPtr = static_cast<uint8_t*>(virt);
    st.execStagingCap = targetBytes;
}

/// @brief Complete SMP bring-up and execute all boot stages after `initBspDescriptorsAndIdt`.
/// @param bootInfo Validated boot descriptor.
/// @param mapper Kernel page table mapper.
/// @param pageBackend Active physical page backend.
/// @satisfies VICTORIOS-VTY-002-02
void completeBootAfterDescriptors(const victorios::boot::BootInfo* bootInfo,
    victorios::mm::PageTableMapper<KernelPageBackend>& mapper, KernelPageBackend& pageBackend) noexcept
{
    victorios::hal::MadtInfo madtInfo {};
    initLapicAndIoApic(bootInfo, mapper, madtInfo);
    const victorios::boot::BootModule* ramdiskMod = bootInfo->findModule("ramdisk.tar");
    victorios::types::Span<const uint8_t> tarSpan {};
    if (ramdiskMod != nullptr) {
        tarSpan = victorios::types::Span<const uint8_t>(
            addrToConstPtr<uint8_t>(ramdiskMod->virtualAddress), static_cast<size_t>(ramdiskMod->sizeBytes));
    }
    victorios::fs::TarEntryView skipEntry {};
    const bool skipBootSelfTests
        = !tarSpan.empty() && victorios::fs::TarArchive::findEntry(tarSpan, "etc/skip_selftests", skipEntry);
    if (skipBootSelfTests) {
        g_console.writeString("[VICTORIOS] Fast boot: skipping boot self-tests\n");
    }
    bringUpSmpProcessors(mapper, pageBackend, madtInfo, !skipBootSelfTests);
    kernelState().scheduler.setCpuCount(kernelState().onlineCpuCount);
    runPostSmpBootStages(bootInfo, mapper, pageBackend, tarSpan, skipBootSelfTests);
}

/// @brief Initialise software `EDAC` and run its boot self-test when enabled.
/// @param bootInfo Validated boot descriptor.
/// @param pmm Initialised `PhysicalAllocator`.
/// @param pageBackend Active physical page backend.
/// @satisfies VICTORIOS-VTY-002-02
void initEdacAtBoot(const victorios::boot::BootInfo* bootInfo, victorios::mm::PhysicalAllocator& pmm,
    KernelPageBackend& pageBackend) noexcept
{
    const victorios::boot::BootModule* ramdiskMod = bootInfo->findModule("ramdisk.tar");
    victorios::types::Span<const uint8_t> tarSpan {};
    if (ramdiskMod != nullptr) {
        tarSpan = victorios::types::Span<const uint8_t>(
            addrToConstPtr<uint8_t>(ramdiskMod->virtualAddress), static_cast<size_t>(ramdiskMod->sizeBytes));
    }
    initEdacSubsystem(bootInfo, tarSpan, pmm, pageBackend);
    initRedundancySubsystem(tarSpan);
    victorios::fs::TarEntryView skipEntry {};
    const bool skipSelfTests
        = !tarSpan.empty() && victorios::fs::TarArchive::findEntry(tarSpan, "etc/skip_selftests", skipEntry);
    if (!skipSelfTests) {
        runEdacBootSelfTest(pageBackend);
        runRedundancyBootSelfTest();
    }
}

} // namespace victorios::kernel

/// @brief Run C++23 microkernel initialisation in the higher-half address space.
/// @param bootInfo Validated BootInfo structure from the UEFI bootloader.
/// @satisfies VICTORIOS-VTY-002-02
extern "C" __attribute__((no_stack_protector)) void kernelMain(const victorios::boot::BootInfo* bootInfo)
{
    victorios::kernel::logAndValidateBootInfo(bootInfo);
    victorios::mm::PhysicalAllocator pmm {};
    victorios::kernel::initPhysicalAllocator(bootInfo, pmm);
    victorios::kernel::enableCpuSecurityFeatures();
    victorios::kernel::seedKernelEntropy(bootInfo);
    uint64_t guard = 0ULL;
    // misra-cpp23-exempt: MISRA-M23-039 (best-effort-cleanup) - best-effort entropy fill on fallback path
    (void)victorios::kernel::kernelRandomBytes(static_cast<uint8_t*>(static_cast<void*>(&guard)), sizeof(guard));
    guard &= ~0xFFULL;
    if (guard != 0ULL) {
        __stack_chk_guard = guard;
    }

    victorios::kernel::KernelState& st = victorios::kernel::kernelState();
    victorios::kernel::KernelPageBackend pageBackend {
        .allocator  = victorios::types::NotNull<victorios::mm::PhysicalAllocator*>(pmm),
        .hhdmOffset = bootInfo->hhdmOffset,
    };
    st.kernelHhdmOffset  = bootInfo->hhdmOffset;
    st.activePageBackend = &pageBackend;
    st.zeroPagePhys      = pageBackend.allocateZeroedFrame();
    st.vdsoPagePhys      = pageBackend.allocateZeroedFrame();
    victorios::kernel::publishVdsoClock(st.timerTicks);
    victorios::mm::PageTableMapper<victorios::kernel::KernelPageBackend> mapper(pageBackend);

    st.kernelPml4Phys = bootInfo->pml4PhysicalBase;
    mapper.clearRootEntry(st.kernelPml4Phys, 0U);
    victorios::kernel::unmapKernelStackGuards(mapper);
    victorios::kernel::verifyPmmAndHeap(pmm, mapper, pageBackend);
    victorios::kernel::initExecStagingBuffer(pmm, pageBackend);
    victorios::kernel::initSharedRegionPool(pmm, pageBackend);
    victorios::kernel::initEdacAtBoot(bootInfo, pmm, pageBackend);
    victorios::kernel::initBspDescriptorsAndIdt();
    victorios::kernel::completeBootAfterDescriptors(bootInfo, mapper, pageBackend);
    victorios::kernel::shutdownWithExitCode(victorios::hal::kQemuExitSuccessCode);
}
