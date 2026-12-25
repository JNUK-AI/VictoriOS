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

    requirement def <'VICTORIOS-SMP-006'> EagerFxsaveContextSwitch {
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
            'standard' = "ACPI 6.5";
            volume = "System Description Tables";
            clause = "Sec. 5.2.12";
            normType = "shall";
        }
        doc /* The boot handoff validator shall check magic signatures, version fields, memory regions, and module bounds. */
    }

    requirement def <'VICTORIOS-SMP-001-03'> AcpiMadtCpuDiscoveryLeaf03 {
        @NormativeRef {
            'standard' = "ACPI 6.5";
            volume = "System Description Tables";
            clause = "Sec. 5.2.12";
            normType = "shall";
        }
        doc /* The IOAPIC controller shall mask, unmask, and route hardware interrupts within valid pin bounds. */
    }

    requirement def <'VICTORIOS-SMP-001-04'> AcpiMadtCpuDiscoveryLeaf04 {
        @NormativeRef {
            'standard' = "ACPI 6.5";
            volume = "System Description Tables";
            clause = "Sec. 5.2.12";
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
}
