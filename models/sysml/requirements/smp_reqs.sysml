package VictoriosSmpRequirements {
    doc /* Multi-core SMP bootstrap, synchronization, TLB shootdown, and scheduler requirements. */
    private import VictoriosNormativeRef::*;

    requirement def <'VICTORIOS-SMP-001'> AcpiMadtCpuDiscovery {
        @NormativeRef {
            'standard' = "ACPI 6.5";
            volume = "System Description Tables";
            clause = "Sec. 5.2.12";
            normType = "shall";
        }
        doc /* The firmware parser shall enumerate up to 16 enabled processor descriptors safely. */
    }

    requirement def <'VICTORIOS-SMP-002'> ApInitSipiBootstrap {
        @NormativeRef {
            'standard' = "Intel SDM";
            volume = "Vol. 3A";
            clause = "Sec. 11.4";
            normType = "shall";
        }
        doc /* The boot controller shall start secondary processors using init and startup interrupts. */
    }

    requirement def <'VICTORIOS-SMP-003'> PerCpuStateAndIstStacks {
        @NormativeRef {
            'standard' = "Intel SDM";
            volume = "Vol. 3A";
            clause = "Sec. 6.14";
            normType = "shall";
        }
        doc /* Each processor shall isolate its descriptor tables, interrupt stacks, and per-processor state. */
    }

    requirement def <'VICTORIOS-SMP-004'> TypedSpinLocksAndHierarchy {
        @NormativeRef {
            'standard' = "VICTORIOS-SMP";
            volume = "Microkernel";
            clause = "VICTORIOS-SMP-004";
            normType = "shall";
        }
        doc /* Kernel locks shall separate interrupt-safe spins and enforce an acyclic global lock hierarchy. */
    }

    requirement def <'VICTORIOS-SMP-005'> SynchronousTlbShootdown {
        @NormativeRef {
            'standard' = "Intel SDM";
            volume = "Vol. 3A";
            clause = "Sec. 4.10.4";
            normType = "shall";
        }
        doc /* The kernel shall complete synchronous translation-buffer shootdowns before reusing any memory frame. */
    }

    requirement def <'VICTORIOS-SMP-006'> LazyFxsaveContextSwitch {
        @NormativeRef {
            'standard' = "Intel SDM";
            volume = "Vol. 3A";
            clause = "Sec. 13.5";
            normType = "shall";
        }
        doc /* Context switches shall manage lazy floating-point ownership safely across all processor cores. */
    }

    requirement def <'VICTORIOS-SMP-007'> SmpSchedulerAndSysconf {
        @NormativeRef {
            'standard' = "IEEE Std 1003.1-2024";
            volume = "XSH";
            clause = "sysconf";
            normType = "shall";
        }
        doc /* The scheduler shall maintain per-processor run queues and accurate processor counts. */
    }

    requirement def <'VICTORIOS-SMP-001-01'> AcpiMadtCpuDiscoveryLeaf01 {
        @NormativeRef {
            'standard' = "ACPI 6.5";
            volume = "System Description Tables";
            clause = "Sec. 5.2.12";
            normType = "shall";
        }
        doc /* The ACPI parser shall enumerate up to 16 local APIC entries and validate table checksums. */
    }

    requirement def <'VICTORIOS-SMP-001-02'> AcpiMadtCpuDiscoveryLeaf02 {
        @NormativeRef {
            'standard' = "UEFI 2.10";
            volume = "Boot Services";
            clause = "Sec. 7.2";
            normType = "shall";
        }
        doc /* The boot handoff validator shall check magic signatures, version fields, memory regions, and module bounds. */
    }

    requirement def <'VICTORIOS-SMP-001-03'> AcpiMadtCpuDiscoveryLeaf03 {
        @NormativeRef {
            'standard' = "ACPI 6.5";
            volume = "System Description Tables";
            clause = "Sec. 5.2.12.3 IOAPIC";
            normType = "shall";
        }
        doc /* The IOAPIC controller shall mask, unmask, and route hardware interrupts within valid pin bounds. */
    }

    requirement def <'VICTORIOS-SMP-001-04'> AcpiMadtCpuDiscoveryLeaf04 {
        @NormativeRef {
            'standard' = "Intel SDM";
            volume = "Vol. 2";
            clause = "IN / OUT Instructions";
            normType = "shall";
        }
        doc /* The port input-output wrapper shall isolate raw x86 port reads and writes from pure kernel logic. */
    }

    requirement def <'VICTORIOS-SMP-009'> ServerLockPrimitives {
        @NormativeRef {
            'standard' = "VICTORIOS-SMP";
            volume = "Userspace";
            clause = "VICTORIOS-SMP-009";
            normType = "shall";
        }
        doc /* Server locks shall enforce mutual exclusion and reader-writer exclusion with bounded spins and futex fallback. */
    }

    requirement def <'VICTORIOS-SMP-001-05'> AcpiMadtCpuDiscoveryLeaf05 {
        @NormativeRef {
            'standard' = "VICTORIOS-TCB";
            volume = "Assurance Boundary";
            clause = "VICTORIOS-TCB-005";
            normType = "shall";
        }
        doc /* The kernel internal header shall declare shared SMP state and lock hierarchy types. */
    }

    requirement def <'VICTORIOS-SMP-001-06'> AcpiMadtCpuDiscoveryLeaf06 {
        @NormativeRef {
            'standard' = "VICTORIOS-TCB";
            volume = "Assurance Boundary";
            clause = "VICTORIOS-TCB-005";
            normType = "shall";
        }
        doc /* The kernel main unit shall initialise BSP descriptors, timers, and boot services. */
    }

    requirement def <'VICTORIOS-SMP-001-07'> AcpiMadtCpuDiscoveryLeaf07 {
        @NormativeRef {
            'standard' = "VICTORIOS-TCB";
            volume = "Assurance Boundary";
            clause = "VICTORIOS-TCB-005";
            normType = "shall";
        }
        doc /* The kernel interrupt unit shall route APIC, IPI, and device interrupts safely. */
    }

    requirement def <'VICTORIOS-SMP-001-08'> AcpiMadtCpuDiscoveryLeaf08 {
        @NormativeRef {
            'standard' = "VICTORIOS-TCB";
            volume = "Assurance Boundary";
            clause = "VICTORIOS-TCB-005";
            normType = "shall";
        }
        doc /* The kernel scheduler unit shall dispatch threads across per-CPU run queues safely. */
    }

    requirement def <'VICTORIOS-SMP-001-09'> AcpiMadtCpuDiscoveryLeaf09 {
        @NormativeRef {
            'standard' = "VICTORIOS-TCB";
            volume = "Assurance Boundary";
            clause = "VICTORIOS-TCB-005";
            normType = "shall";
        }
        doc /* The kernel SMP unit shall bring up secondary cores and run TLB shootdowns. */
    }

    requirement def <'VICTORIOS-SMP-001-10'> AcpiMadtCpuDiscoveryLeaf10 {
        @NormativeRef {
            'standard' = "VICTORIOS-TCB";
            volume = "Assurance Boundary";
            clause = "VICTORIOS-TCB-005";
            normType = "shall";
        }
        doc /* The kernel declaration header shall expose cross-unit syscall, scheduler, memory, and interrupt interfaces cleanly. */
    }

    requirement def <'VICTORIOS-SMP-001-11'> AcpiMadtCpuDiscoveryLeaf11 {
        @NormativeRef {
            'standard' = "VICTORIOS-TCB";
            volume = "Assurance Boundary";
            clause = "VICTORIOS-TCB-005";
            normType = "shall";
        }
        doc /* The bootstrap loader unit shall spawn initial Ring-3 servers and provision root endpoint capabilities. */
    }

    requirement def <'VICTORIOS-SMP-001-23'> AcpiMadtCpuDiscoveryLeaf23 {
        @NormativeRef {
            'standard' = "VICTORIOS-TCB";
            volume = "Assurance Boundary";
            clause = "VICTORIOS-TCB-005";
            normType = "shall";
        }
        doc /* The server bootstrapper shall mint hardware framebuffer, keyboard, storage, and network capabilities into server CNodes. */
    }

    requirement def <'VICTORIOS-SMP-001-12'> AcpiMadtCpuDiscoveryLeaf12 {
        @NormativeRef {
            'standard' = "VICTORIOS-TCB";
            volume = "Assurance Boundary";
            clause = "VICTORIOS-TCB-005";
            normType = "shall";
        }
        doc /* The thread lifecycle unit shall execute thread creation, exit teardown, and waiter wakeups under scheduler locks. */
    }

    requirement def <'VICTORIOS-SMP-007-01'> SmpSchedulerAndSysconfLeaf01 {
        @NormativeRef {
            'standard' = "IEEE Std 1003.1-2024";
            volume = "XSH";
            clause = "sysconf";
            normType = "shall";
        }
        doc /* The scheduler shall dispatch per-processor threads, account preemption ticks, and balance runnable workloads. */
    }

    requirement def <'VICTORIOS-SMP-007-02'> SmpSchedulerAndSysconfLeaf02 {
        @NormativeRef {
            'standard' = "IEEE Std 1003.1-2024";
            volume = "XSH";
            clause = "sysconf";
            normType = "shall";
        }
        doc /* The run-queue container shall maintain priority bitmaps, clamp processor indices, and enqueue runnable threads. */
    }
}
