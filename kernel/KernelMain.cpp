#include "KernelInternal.hpp"

/// @brief Non-zero after `CR4.SMAP` is enabled so `Interrupts.S` clears `AC` on entry.
// misra-cpp23-exempt: MISRA-M23-015 (constexpr-cpp23) - assembly ABI symbol
extern "C" uint8_t g_smapEnabled = 0U;

/// @brief Global kernel stack-protector canary seeded from `ChaCha20` entropy during boot.
// misra-cpp23-exempt: MISRA-M23-015 (constexpr-cpp23) - compiler stack-protector ABI
extern "C" uint64_t __stack_chk_guard = 0x595E9FBD94FDA766ULL;

/// @brief Halt the system cleanly when kernel stack-protector canary verification fails.
extern "C" [[noreturn]] void __stack_chk_fail(void)
{
    victorios::kernel::g_console.writeString("[VICTORIOS] PANIC: kernel stack smashing detected\n");
    victorios::kernel::shutdownWithExitCode(victorios::hal::kQemuExitFailureCode);
}

namespace victorios::kernel {

/// @brief Return the single mutable `KernelState` instance owned by the microkernel.
KernelState& kernelState() noexcept
{
    static KernelState state { };
    return state;
}

/// @brief Return the single zero-initialised `.bss` buffer container owned by the microkernel.
KernelBssStorage& kernelBss() noexcept
{
    static KernelBssStorage bss { };
    return bss;
}

namespace {

/// @brief Print a boot failure diagnostic and exit QEMU with failure status.
/// @param msg Null-terminated failure message.
[[noreturn]] void failBoot(const char* msg) noexcept
{
    g_console.writeString(msg);
    shutdownWithExitCode(victorios::hal::kQemuExitFailureCode);
}

/// @brief Initialise the physical memory allocator and CoW reference count table from `bootInfo`.
/// @param bootInfo Validated boot handoff descriptor.
/// @param pmm PhysicalAllocator instance to initialise.
void initPhysicalAllocator(const victorios::boot::BootInfo* bootInfo, victorios::mm::PhysicalAllocator& pmm) noexcept
{
    KernelBssStorage& bss  = kernelBss();
    uint64_t highestUsable = 0ULL;
    for (uint32_t i = 0U; i < bootInfo->regionCount; ++i) {
        const victorios::boot::MemoryRegion& r = bootInfo->regions[i];
        if ((r.kind == victorios::boot::MemoryKind::Usable) && (r.lengthBytes != 0ULL)) {
            const uint64_t end = r.baseAddress + r.lengthBytes;
            if (end > highestUsable) {
                highestUsable = end;
            }
        }
    }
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

/// @brief Initialise Local `APIC` periodic timer and `ACPI` `MADT`/`IOAPIC` controller.
/// @param bootInfo Validated boot descriptor.
/// @param mapper Kernel page table mapper.
/// @param outMadtInfo Output parsed ACPI MADT table.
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
    const uint64_t ioApicPhys    = (madtParsed && (outMadtInfo.ioApicCount > 0U)) ? outMadtInfo.ioApics[0].mmioAddress
                                                                                  : victorios::hal::kIoApicDefaultPhys;
    const uint32_t ioApicGsiBase = (madtParsed && (outMadtInfo.ioApicCount > 0U)) ? outMadtInfo.ioApics[0].gsiBase : 0U;
    const uint64_t ioApicVirt    = victorios::mm::kMmioRemapBase + victorios::mm::kPageSize4K;
    if (mapper.mapPage4K(st.kernelPml4Phys, ioApicVirt, ioApicPhys, kMmioFlags)) {
        asm volatile("invlpg (%0)" : : "r"(ioApicVirt) : "memory");
        if (st.ioApic.initialize(static_cast<uintptr_t>(ioApicVirt), ioApicGsiBase)
            && (st.ioApic.entryCount() >= 16U)) {
            st.ioApicReady = true;
            g_console.writeString("[VICTORIOS] IOAPIC: OK\n");
        }
    }
}

/// @brief Execute the Milestone 3 preemptive worker self-test.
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

/// @brief Execute the Milestone 3 Ring-3 syscall smoke test.
/// @param userSpace Active `UserAddressSpace` helper.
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

/// @brief Execute the Milestone 4 isolated capability IPC self-test (`init.elf` + `client.elf`).
/// @param userSpace Active `UserAddressSpace` helper.
/// @param initMod BootModule for `init.elf`.
/// @param clientMod BootModule for `client.elf`.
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
    if ((candGsi < st.ioApic.gsiBase()) || (candGsi >= st.ioApic.gsiBase() + st.ioApic.entryCount())
        || (candGsi >= victorios::arch::x86_64::kMaxIoApicIrqs)) {
        return;
    }
    const uint8_t ioPin = static_cast<uint8_t>(candGsi - st.ioApic.gsiBase());
    const uint8_t vec   = static_cast<uint8_t>(victorios::arch::x86_64::kVectorIrqBase + candGsi);
    const victorios::hal::IoApicRouteConfig nicRoute { vec, static_cast<uint8_t>(st.lapic.readId()), false, true,
        true };
    if (st.ioApic.routeIrq(ioPin, nicRoute)) {
        st.nicIrqGsi = candGsi;
    }
}

/// @brief Probe PCI for Intel e1000 NIC, allocate DMA, attach VT-d, and route IOAPIC IRQ.
/// @param pageBackend Active physical page backend.
/// @param vtdTables Active Intel VT-d domain table.
/// @param vtdReady In/out flag tracking VT-d table validity.
void probeE1000Nic(KernelPageBackend& pageBackend, victorios::hal::VtdDomainTable<KernelPageBackend>& vtdTables,
    bool& vtdReady) noexcept
{
    KernelState& st = kernelState();
    victorios::hal::PciDeviceLocation nicLoc { };
    if (!victorios::hal::PciConfigSpace<victorios::hal::X86PortIo>::findDevice(
            victorios::hal::kE1000VendorId, victorios::hal::kE1000DeviceId, nicLoc)
        || (nicLoc.bar0 == 0ULL)) {
        return;
    }
    victorios::hal::PciConfigSpace<victorios::hal::X86PortIo>::enableBusMasterAndMemory(
        nicLoc.bus, nicLoc.device, nicLoc.function);
    const uint64_t dmaPhys = pageBackend.allocator->allocateContiguousFrames(victorios::hal::kE1000DmaPages);
    if (dmaPhys == 0ULL) {
        return;
    }
    const uint64_t dmaBytes = static_cast<uint64_t>(victorios::hal::kE1000DmaPages) * victorios::mm::kPageSize4K;
    memset(pageBackend.physToVirt(dmaPhys), 0, dmaBytes);
    if (!st.objectTable.registerFrame(nicLoc.bar0, victorios::hal::kE1000MmioSize, st.nicMmioFrameId, true)
        || !st.objectTable.registerFrame(dmaPhys, dmaBytes, st.nicDmaFrameId, false)) {
        st.nicMmioFrameId = 0ULL;
        st.nicDmaFrameId  = 0ULL;
        return;
    }
    if (vtdReady) {
        uint64_t nicSlpt = 0ULL;
        if (!vtdTables.createDomain(1U, nicSlpt)
            || !vtdTables.mapDmaRange(nicSlpt, dmaPhys, dmaPhys, victorios::hal::kE1000DmaPages, true)
            || !vtdTables.attachDevice(nicLoc.bus, nicLoc.device, nicLoc.function, 1U, nicSlpt)) {
            vtdReady = false;
        }
    }
    routeE1000IoApicIrq(nicLoc);
    g_console.writeString("[VICTORIOS] PCI e1000: OK\n");
}

/// @brief Probe PCI for AHCI SATA controller, allocate DMA, and attach VT-d domain.
/// @param pageBackend Active physical page backend.
/// @param vtdTables Active Intel VT-d domain table.
/// @param vtdReady In/out flag tracking VT-d table validity.
void probeAhciController(KernelPageBackend& pageBackend, victorios::hal::VtdDomainTable<KernelPageBackend>& vtdTables,
    bool& vtdReady) noexcept
{
    KernelState& st = kernelState();
    victorios::hal::PciDeviceLocation ahciLoc { };
    if (!victorios::hal::PciConfigSpace<victorios::hal::X86PortIo>::findDeviceByClass(
            victorios::hal::kPciClassStorage, victorios::hal::kPciSubclassSata, victorios::hal::kPciProgIfAhci, ahciLoc)
        || (ahciLoc.bar5 == 0ULL)) {
        return;
    }
    victorios::hal::PciConfigSpace<victorios::hal::X86PortIo>::enableBusMasterAndMemory(
        ahciLoc.bus, ahciLoc.device, ahciLoc.function);
    const uint64_t dmaPhys = pageBackend.allocator->allocateContiguousFrames(victorios::hal::kAhciDmaPages);
    if (dmaPhys == 0ULL) {
        return;
    }
    const uint64_t dmaBytes = static_cast<uint64_t>(victorios::hal::kAhciDmaPages) * victorios::mm::kPageSize4K;
    memset(pageBackend.physToVirt(dmaPhys), 0, dmaBytes);
    if (!st.objectTable.registerFrame(ahciLoc.bar5, victorios::hal::kAhciMmioSize, st.blkMmioFrameId, true)
        || !st.objectTable.registerFrame(dmaPhys, dmaBytes, st.blkDmaFrameId, false)) {
        st.blkMmioFrameId = 0ULL;
        st.blkDmaFrameId  = 0ULL;
        return;
    }
    if (vtdReady) {
        uint64_t blkSlpt = 0ULL;
        if (!vtdTables.createDomain(2U, blkSlpt)
            || !vtdTables.mapDmaRange(blkSlpt, dmaPhys, dmaPhys, victorios::hal::kAhciDmaPages, true)
            || !vtdTables.attachDevice(ahciLoc.bus, ahciLoc.device, ahciLoc.function, 2U, blkSlpt)) {
            vtdReady = false;
        }
    }
    g_console.writeString("[VICTORIOS] PCI AHCI: OK\n");
}

/// @brief Seed `CMOS` `RTC`, discover Intel VT-d `DMAR`, probe PCI devices, and activate `IOMMU`.
/// @param bootInfo Validated boot descriptor.
/// @param mapper Kernel page table mapper.
/// @param pageBackend Active physical page backend.
void probeHardwareAndIommu(const victorios::boot::BootInfo* bootInfo,
    victorios::mm::PageTableMapper<KernelPageBackend>& mapper, KernelPageBackend& pageBackend) noexcept
{
    KernelState& st  = kernelState();
    int64_t rtcEpoch = 0LL;
    if (victorios::hal::CmosRtc<victorios::hal::X86PortIo>::readEpochSeconds(rtcEpoch)) {
        setKernelRealtime(rtcEpoch, 0LL);
        g_console.writeString("[VICTORIOS] CMOS RTC: OK\n");
    }
    victorios::hal::DmarInfo dmarInfo { };
    victorios::hal::VtdDomainTable<KernelPageBackend> vtdTables(pageBackend);
    bool vtdReady = false;
    if (victorios::hal::AcpiDmarParser<KernelPhysReader>::parse(bootInfo->acpiRsdpPhysical, dmarInfo)
        && (dmarInfo.unitCount > 0U)) {
        const uint64_t iommuVirt      = victorios::mm::kMmioRemapBase + (2ULL * victorios::mm::kPageSize4K);
        constexpr uint64_t kMmioFlags = victorios::mm::kFlagWritable | victorios::mm::kFlagCacheDisable
            | victorios::mm::kFlagWriteThrough | victorios::mm::kFlagNoExecute;
        if (mapper.mapPage4K(st.kernelPml4Phys, iommuVirt, dmarInfo.units[0].registerBase, kMmioFlags)) {
            asm volatile("invlpg (%0)" : : "r"(iommuVirt) : "memory");
            if (st.iommu.probe(static_cast<uintptr_t>(iommuVirt))
                && vtdTables.initialize(st.iommu.addressWidthCode())) {
                vtdReady = true;
            }
        }
    }
    probeE1000Nic(pageBackend, vtdTables, vtdReady);
    probeAhciController(pageBackend, vtdTables, vtdReady);
    if (vtdReady) {
        st.iommuRootPhys = vtdTables.rootTablePhys();
        if (st.iommu.setRootTable(st.iommuRootPhys) && st.iommu.invalidateGlobal() && st.iommu.enableTranslation()
            && !st.iommu.hasPendingFault()) {
            st.iommuReady = true;
            g_console.writeString("[VICTORIOS] IOMMU VT-d: OK\n");
        }
    }
}

/// @brief Table entry describing one Milestone 5 (`M5`) CNode capability insertion.
struct M5CapEntry {
    /// @brief Target CNode index in `m5CNodes[0..5]`.
    uint8_t cnodeIdx;
    /// @brief Target slot index inside the CNode.
    uint32_t slot;
    /// @brief Capability kind.
    victorios::ipc::CapabilityKind kind;
    /// @brief Permission bitmask.
    uint32_t rights;
    /// @brief Kernel object identifier.
    uint64_t objectId;
    /// @brief Optional endpoint badge.
    uint64_t badge;
};

/// @brief Attach optional AHCI and e1000 hardware capabilities to `m5CNodes`.
/// @return True when all device capabilities inserted cleanly.
bool populateM5DeviceCNodes() noexcept
{
    KernelState& st                               = kernelState();
    constexpr uint32_t kRw                        = victorios::ipc::kRightRead | victorios::ipc::kRightWrite;
    constexpr victorios::ipc::CapabilityKind kMem = victorios::ipc::CapabilityKind::MemoryFrame;
    if ((st.blkMmioFrameId != 0ULL) && (st.blkDmaFrameId != 0ULL)) {
        const victorios::ipc::Capability mmio { kMem, victorios::ipc::CapabilityRights { kRw }, st.blkMmioFrameId,
            0ULL };
        const victorios::ipc::Capability dma { kMem, victorios::ipc::CapabilityRights { kRw }, st.blkDmaFrameId, 0ULL };
        if (!st.m5CNodes[1].insert(3U, mmio) || !st.m5CNodes[1].insert(4U, dma)) {
            return false;
        }
    }
    if ((st.nicMmioFrameId == 0ULL) || (st.nicDmaFrameId == 0ULL)) {
        return true;
    }
    const victorios::ipc::Capability mmio { kMem, victorios::ipc::CapabilityRights { kRw }, st.nicMmioFrameId, 0ULL };
    const victorios::ipc::Capability dma { kMem, victorios::ipc::CapabilityRights { kRw }, st.nicDmaFrameId, 0ULL };
    if (!st.m5CNodes[3].insert(3U, mmio) || !st.m5CNodes[3].insert(4U, dma)) {
        return false;
    }
    if (st.ioApicReady && (st.nicIrqGsi < victorios::arch::x86_64::kMaxIoApicIrqs)) {
        const victorios::ipc::Capability irqCap { victorios::ipc::CapabilityKind::Irq,
            victorios::ipc::CapabilityRights { kRw }, victorios::ipc::encodeIrqGsi(st.nicIrqGsi), 0ULL };
        return st.m5CNodes[3].insert(5U, irqCap);
    }
    return true;
}

/// @brief Populate `m5CNodes[0..5]` with endpoints, IPC frames, and optional device capabilities.
/// @param eps Endpoint IDs `[drv, blk, vfs, net, posix]`.
/// @param fids Frame IDs `[cliPosix, posixVfs, vfsDrv, posixNet, vfsBlk]`.
/// @param ramdiskFrameId Registered ramdisk frame ID.
/// @return True when all capabilities inserted cleanly.
bool populateM5CNodes(const uint64_t (&eps)[5], const uint64_t (&fids)[5], uint64_t ramdiskFrameId) noexcept
{
    KernelState& st                               = kernelState();
    constexpr uint32_t kRw                        = victorios::ipc::kRightRead | victorios::ipc::kRightWrite;
    constexpr uint32_t kAll                       = victorios::ipc::kRightAll;
    constexpr uint32_t kRd                        = victorios::ipc::kRightRead;
    constexpr uint32_t kWr                        = victorios::ipc::kRightWrite;
    constexpr victorios::ipc::CapabilityKind kEp  = victorios::ipc::CapabilityKind::Endpoint;
    constexpr victorios::ipc::CapabilityKind kMem = victorios::ipc::CapabilityKind::MemoryFrame;

    const uint64_t cmosPort = victorios::ipc::encodeIoPortRange(victorios::hal::kCmosIndexPort, 2U);
    const M5CapEntry entries[] {
        { 0U, 1U, kEp, kAll, eps[0], 0ULL },
        { 0U, 2U, kMem, kRw, fids[2], 0ULL },
        { 0U, 3U, kMem, kRd, ramdiskFrameId, 0ULL },
        { 0U, 4U, victorios::ipc::CapabilityKind::IoPort, kRw, cmosPort, 0ULL },
        { 1U, 1U, kEp, kAll, eps[1], 0ULL },
        { 1U, 2U, kMem, kRw, fids[4], 0ULL },
        { 2U, 1U, kEp, kAll, eps[2], 0ULL },
        { 2U, 2U, kEp, kWr, eps[0], 0x02ULL },
        { 2U, 3U, kMem, kRw, fids[1], 0ULL },
        { 2U, 4U, kMem, kRw, fids[2], 0ULL },
        { 2U, 5U, kEp, kWr, eps[1], 0x05ULL },
        { 2U, 6U, kMem, kRw, fids[4], 0ULL },
        { 3U, 1U, kEp, kAll, eps[3], 0ULL },
        { 3U, 2U, kMem, kRw, fids[3], 0ULL },
        { 4U, 1U, kEp, kAll, eps[4], 0ULL },
        { 4U, 2U, kEp, kWr, eps[2], 0x03ULL },
        { 4U, 3U, kMem, kRw, fids[0], 0ULL },
        { 4U, 4U, kMem, kRw, fids[1], 0ULL },
        { 4U, 5U, kEp, kWr, eps[3], 0x04ULL },
        { 4U, 6U, kMem, kRw, fids[3], 0ULL },
        { 5U, 1U, kEp, kWr, eps[4], 0x10ULL },
        { 5U, 2U, kMem, kRw, fids[0], 0ULL },
    };
    for (const M5CapEntry& e : entries) {
        const victorios::ipc::Capability cap { e.kind, victorios::ipc::CapabilityRights { e.rights }, e.objectId,
            e.badge };
        if (!st.m5CNodes[e.cnodeIdx].insert(e.slot, cap)) {
            return false;
        }
    }
    return populateM5DeviceCNodes();
}

/// @brief Load all 6 Milestone 5 threads into their address spaces and configure server priorities.
/// @param userSpace Active `UserAddressSpace` helper.
/// @param mods Boot modules `[drv, blk, vfs, net, posix, m5client]`.
/// @param clientPosixPhys Physical base of the client-to-POSIX IPC buffer.
void loadM5Threads(victorios::mm::UserAddressSpace<KernelPageBackend>& userSpace,
    const victorios::boot::BootModule* const (&mods)[6], uint64_t clientPosixPhys) noexcept
{
    KernelState& st       = kernelState();
    KernelBssStorage& bss = kernelBss();
    for (size_t i = 0U; i < 6U; ++i) {
        const UserModuleInitSpec spec { 10ULL + static_cast<uint64_t>(i), st.kernelPml4Phys, mods[i], &st.m5CNodes[i],
            bss.m5KernelStacks[i].top() };
        if (!initUserModuleThread(st.m5Threads[i], userSpace, spec)) {
            failBoot("[VICTORIOS] M5 load: FAIL\n");
        }
        if (i < 5U) {
            st.m5Threads[i].isProtectedServer = true;
            st.m5Threads[i].pinToBsp          = true;
            st.m5Threads[i].schedPolicy       = victorios::sched::kSchedRr;
            st.m5Threads[i].schedPriority     = victorios::sched::kSchedPriorityMax;
        }
        st.m5Threads[i].signalTableIdx = allocateSignalTable();
        if ((st.m5Threads[i].signalTableIdx < kMaxSignalTables)
            && (st.m5Threads[i].nextMmapAddr > st.processNextMmapAddr[st.m5Threads[i].signalTableIdx])) {
            st.processNextMmapAddr[st.m5Threads[i].signalTableIdx] = st.m5Threads[i].nextMmapAddr;
        }
    }
    st.m5Threads[5].ipcFramePhys = clientPosixPhys;
}

/// @brief Schedule and verify all 6 Milestone 5 threads exit with status zero.
void executeAndVerifyM5Threads() noexcept
{
    KernelState& st = kernelState();
    if (!st.scheduler.initialize(&st.bootstrapThread)) {
        failBoot("[VICTORIOS] M5 sched: FAIL\n");
    }
    for (size_t i = 0U; i < 6U; ++i) {
        if (!st.scheduler.addThread(&st.m5Threads[i])) {
            failBoot("[VICTORIOS] M5 sched: FAIL\n");
        }
    }
    victorios::sched::ThreadControlBlock* m5First = st.scheduler.scheduleNext();
    if ((m5First == nullptr) || (m5First == &st.bootstrapThread)) {
        failBoot("[VICTORIOS] M5 sched: FAIL\n");
    }
    switchToThread(&st.bootstrapThread, m5First);
    for (size_t i = 0U; i < 6U; ++i) {
        if ((st.m5Threads[i].state != victorios::sched::ThreadState::Exited) || (st.m5Threads[i].exitCode != 0LL)) {
            failBoot("[VICTORIOS] M5 self-test FAIL\n");
        }
    }
    g_console.writeString("[VICTORIOS] M5 self-test PASS\n");
}

/// @brief Execute the Milestone 5 multi-server Ring-3 integration self-test.
/// @param pageBackend Active physical page backend.
/// @param userSpace Active `UserAddressSpace` helper.
/// @param mods Boot modules `[drv, blk, vfs, net, posix, m5client]`.
/// @param ramdiskFrameId Registered ramdisk frame ID.
void runM5SelfTest(KernelPageBackend& pageBackend, victorios::mm::UserAddressSpace<KernelPageBackend>& userSpace,
    const victorios::boot::BootModule* const (&mods)[6], uint64_t ramdiskFrameId) noexcept
{
    KernelState& st = kernelState();
    uint64_t eps[5] { };
    uint64_t fids[5] { };
    uint64_t phys[5] { };
    for (size_t i = 0U; i < 5U; ++i) {
        phys[i] = pageBackend.allocateZeroedIpcBuffer();
        if ((phys[i] == 0ULL) || (st.objectTable.createEndpoint(eps[i]) == nullptr)
            || !st.objectTable.registerFrame(phys[i], sizeof(victorios::ipc::SharedIpcBuffer), fids[i])) {
            failBoot("[VICTORIOS] M5 objects: FAIL\n");
        }
    }
    if (!populateM5CNodes(eps, fids, ramdiskFrameId)) {
        failBoot("[VICTORIOS] M5 load: FAIL\n");
    }
    loadM5Threads(userSpace, mods, phys[0]);
    executeAndVerifyM5Threads();
}

/// @brief Reset console editing state and detect interactive mode from `ramdisk.tar`.
/// @param tarSpan Read-only view of `ramdisk.tar`.
void configureBootConsoleMode(victorios::types::Span<const uint8_t> tarSpan) noexcept
{
    KernelState& st = kernelState();
    victorios::fs::TarEntryView interactiveEntry { };
    st.interactiveConsole = victorios::fs::TarArchive::findEntry(tarSpan, "etc/interactive", interactiveEntry);
    st.consoleLineLen     = 0U;
    st.consoleLinePos     = 0U;
    st.consoleLineReady   = false;
    st.consoleRawMode     = false;
    st.consoleRawCount    = 0U;
    st.consoleRawPos      = 0U;
}

/// @brief Allocate the client IPC buffer pool and launch `M6` `hello_libc.elf` and `/bin/sh`.
/// @param pageBackend Active physical page backend.
/// @param userSpace Active `UserAddressSpace` helper.
/// @param baseCfg Base `M6` configuration with server modules and ramdiskFrameId.
/// @param tarSpan Read-only view of `ramdisk.tar`.
/// @param skipBootSelfTests True when fast-boot skips `hello_libc.elf`.
void runM6BootPrograms(KernelPageBackend& pageBackend, victorios::mm::UserAddressSpace<KernelPageBackend>& userSpace,
    M6ProgramConfig baseCfg, victorios::types::Span<const uint8_t> tarSpan, bool skipBootSelfTests) noexcept
{
    KernelState& st = kernelState();
    for (size_t s = 0U; s < kMaxClientPoolSlots; ++s) {
        st.clientPoolFrames[s] = pageBackend.allocateZeroedIpcBuffer();
        if ((st.clientPoolFrames[s] == 0ULL)
            || !st.objectTable.registerFrame(
                st.clientPoolFrames[s], sizeof(victorios::ipc::SharedIpcBuffer), st.clientPoolFrameIds[s])) {
            failBoot("[VICTORIOS] M6 pool: FAIL\n");
        }
    }
    st.ramdiskTarSpan = tarSpan;
    if (!skipBootSelfTests) {
        victorios::fs::TarEntryView libcEntry { };
        if (victorios::fs::TarArchive::findEntry(tarSpan, "bin/hello_libc.elf", libcEntry)) {
            const victorios::types::StringView helloArgv[] = { "/bin/hello_libc.elf" };
            const victorios::types::StringView helloEnvp[] = { "PATH=/bin", "HOME=/" };
            baseCfg.elfSpan                                = libcEntry.data;
            baseCfg.argv                                   = helloArgv;
            baseCfg.envp                                   = helloEnvp;
            if (!runM6Program(pageBackend, userSpace, baseCfg)) {
                failBoot("[VICTORIOS] libc smoke: FAIL\n");
            }
            if ((st.cowForkCount > 0ULL) && (st.cowFaultCount > 0ULL)) {
                g_console.writeString("[VICTORIOS] CoW fork: OK\n");
            }
        }
    }
    configureBootConsoleMode(tarSpan);
    victorios::fs::TarEntryView xcuEntry { };
    if (victorios::fs::TarArchive::findEntry(tarSpan, "bin/xcu", xcuEntry)) {
        const victorios::types::StringView xcuArgv[] = { "/bin/sh", "/etc/init.sh" };
        const victorios::types::StringView xcuEnvp[] = { "PATH=/bin", "HOME=/", "TERM=vt100" };
        baseCfg.elfSpan                              = xcuEntry.data;
        baseCfg.argv                                 = xcuArgv;
        baseCfg.envp                                 = xcuEnvp;
        if (!runM6Program(pageBackend, userSpace, baseCfg)) {
            failBoot("[VICTORIOS] M6 self-test FAIL\n");
        }
        g_console.writeString("[VICTORIOS] M6 self-test PASS\n");
    }
}

/// @brief Configure fast `SYSCALL`/`SYSRET` MSRs and `SSE2` on the BSP.
void initBspSyscallMsrs() noexcept
{
    enableSse2();
    writeMsr(victorios::abi::kMsrEfer,
        readMsr(victorios::abi::kMsrEfer) | victorios::abi::kEferSceBit | victorios::abi::kEferNxeBit);
    writeMsr(victorios::abi::kMsrStar,
        victorios::abi::encodeStarMsr(
            victorios::arch::x86_64::kSelectorKernelCode, victorios::arch::x86_64::kSelectorKernelData));
    writeMsr(victorios::abi::kMsrLstar, funcToAddr(&syscallEntry));
    writeMsr(victorios::abi::kMsrFmask, victorios::abi::kFmaskValue);
}

/// @brief Execute post-SMP boot stages: `M3`/`M4`/`M5` self-tests, PCI/IOMMU probe, and `M6` launch.
/// @param bootInfo Validated boot descriptor.
/// @param mapper Kernel page table mapper.
/// @param pageBackend Active physical page backend.
/// @param tarSpan Read-only view of `ramdisk.tar`.
/// @param skipBootSelfTests True when fast-boot skips self-tests.
void runPostSmpBootStages(const victorios::boot::BootInfo* bootInfo,
    victorios::mm::PageTableMapper<KernelPageBackend>& mapper, KernelPageBackend& pageBackend,
    victorios::types::Span<const uint8_t> tarSpan, bool skipBootSelfTests) noexcept
{
    if (!skipBootSelfTests) {
        runM3PreemptSelfTest();
    }
    initBspSyscallMsrs();
    victorios::mm::UserAddressSpace<KernelPageBackend> userSpace(pageBackend);
    if (!skipBootSelfTests) {
        runM3Ring3SelfTest(userSpace);
    }
    const victorios::boot::BootModule* initMod   = bootInfo->findModule("init.elf");
    const victorios::boot::BootModule* clientMod = bootInfo->findModule("client.elf");
    if ((initMod == nullptr) || (!skipBootSelfTests && (clientMod == nullptr))) {
        failBoot("[VICTORIOS] M4 modules: FAIL\n");
    }
    if (!skipBootSelfTests) {
        runM4SelfTest(userSpace, initMod, clientMod);
    }
    probeHardwareAndIommu(bootInfo, mapper, pageBackend);

    const victorios::boot::BootModule* m5Mods[6] {
        bootInfo->findModule("drv.elf"),
        bootInfo->findModule("blk.elf"),
        bootInfo->findModule("vfs.elf"),
        bootInfo->findModule("net.elf"),
        bootInfo->findModule("posix.elf"),
        bootInfo->findModule("m5client.elf"),
    };
    const victorios::boot::BootModule* ramdiskMod = bootInfo->findModule("ramdisk.tar");
    uint64_t ramdiskFrameId                       = 0ULL;
    if ((m5Mods[1] == nullptr) || (ramdiskMod == nullptr)
        || !kernelState().objectTable.registerFrame(ramdiskMod->physicalBase, ramdiskMod->sizeBytes, ramdiskFrameId)) {
        failBoot("[VICTORIOS] M5 objects: FAIL\n");
    }
    if (!skipBootSelfTests) {
        runM5SelfTest(pageBackend, userSpace, m5Mods, ramdiskFrameId);
    }
    const M6ProgramConfig baseCfg { m5Mods[0], m5Mods[1], m5Mods[2], m5Mods[3], m5Mods[4], initMod, ramdiskFrameId, { },
        { }, { } };
    runM6BootPrograms(pageBackend, userSpace, baseCfg, tarSpan, skipBootSelfTests);
}

/// @brief Validate `bootInfo` and print early boot banner and address metadata.
/// @param bootInfo Boot descriptor handed off by the UEFI bootloader.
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

/// @brief Complete SMP bring-up and execute all boot stages after `initBspDescriptorsAndIdt`.
/// @param bootInfo Validated boot descriptor.
/// @param mapper Kernel page table mapper.
/// @param pageBackend Active physical page backend.
void completeBootAfterDescriptors(const victorios::boot::BootInfo* bootInfo,
    victorios::mm::PageTableMapper<KernelPageBackend>& mapper, KernelPageBackend& pageBackend) noexcept
{
    victorios::hal::MadtInfo madtInfo { };
    initLapicAndIoApic(bootInfo, mapper, madtInfo);
    const victorios::boot::BootModule* ramdiskMod = bootInfo->findModule("ramdisk.tar");
    victorios::types::Span<const uint8_t> tarSpan { };
    if (ramdiskMod != nullptr) {
        tarSpan = victorios::types::Span<const uint8_t>(
            addrToConstPtr<uint8_t>(ramdiskMod->virtualAddress), static_cast<size_t>(ramdiskMod->sizeBytes));
    }
    victorios::fs::TarEntryView skipEntry { };
    const bool skipBootSelfTests
        = !tarSpan.empty() && victorios::fs::TarArchive::findEntry(tarSpan, "etc/skip_selftests", skipEntry);
    if (skipBootSelfTests) {
        g_console.writeString("[VICTORIOS] Fast boot: skipping boot self-tests\n");
    }
    bringUpSmpProcessors(mapper, pageBackend, madtInfo, !skipBootSelfTests);
    kernelState().scheduler.setCpuCount(kernelState().onlineCpuCount);
    runPostSmpBootStages(bootInfo, mapper, pageBackend, tarSpan, skipBootSelfTests);
}

} // namespace

} // namespace victorios::kernel

/// @brief Run C++23 microkernel initialisation in the higher-half address space.
/// @param bootInfo Validated BootInfo structure from the UEFI bootloader.
extern "C" __attribute__((no_stack_protector)) void kernelMain(const victorios::boot::BootInfo* bootInfo)
{
    victorios::kernel::logAndValidateBootInfo(bootInfo);
    victorios::mm::PhysicalAllocator pmm { };
    victorios::kernel::initPhysicalAllocator(bootInfo, pmm);
    victorios::kernel::enableCpuSecurityFeatures();
    victorios::kernel::seedKernelEntropy(bootInfo);
    uint64_t guard = 0ULL;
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
    victorios::kernel::initBspDescriptorsAndIdt();
    victorios::kernel::completeBootAfterDescriptors(bootInfo, mapper, pageBackend);
    victorios::kernel::shutdownWithExitCode(victorios::hal::kQemuExitSuccessCode);
}
