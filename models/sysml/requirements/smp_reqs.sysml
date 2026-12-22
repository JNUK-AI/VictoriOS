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
        doc /* Parse ACPI MADT records safely and enumerate up to 16 enabled LAPIC processor entries. */
    }

    requirement def <'VICTORIOS-SMP-002'> ApInitSipiBootstrap {
        @NormativeRef {
            'standard' = "Intel SDM";
            volume = "Vol. 3A";
            clause = "Sec. 11.4";
            normType = "shall";
        }
        doc /* Bring up Application Processors via LAPIC INIT and SIPI messages using ApTrampoline.S. */
    }

    requirement def <'VICTORIOS-SMP-003'> PerCpuStateAndIstStacks {
        @NormativeRef {
            'standard' = "Intel SDM";
            volume = "Vol. 3A";
            clause = "Sec. 6.14";
            normType = "shall";
        }
        doc /* Isolate per-CPU GDT, TSS IST stacks (#DF, #NMI, #MC, #DB), kernel guard pages, and GS/SWAPGS PerCpuData. */
    }

    requirement def <'VICTORIOS-SMP-004'> TypedSpinLocksAndHierarchy {
        @NormativeRef {
            'standard' = "VICTORIOS-SMP";
            volume = "Microkernel";
            clause = "VICTORIOS-SMP-004";
            normType = "shall";
        }
        doc /* Separate IrqSpinLock from SpinLock in the type system, serialize kernel execve scratch buffers, and enforce the acyclic global lock hierarchy. */
    }

    requirement def <'VICTORIOS-SMP-005'> SynchronousTlbShootdown {
        @NormativeRef {
            'standard' = "Intel SDM";
            volume = "Vol. 3A";
            clause = "Sec. 4.10.4";
            normType = "shall";
        }
        doc /* Complete synchronous IPI TLB shootdowns with atomic acknowledgments and timeout recovery under x86-TSO before frame reuse. */
    }

    requirement def <'VICTORIOS-SMP-006'> EagerFxsaveContextSwitch {
        @NormativeRef {
            'standard' = "Intel SDM";
            volume = "Vol. 3A";
            clause = "Sec. 13.5";
            normType = "shall";
        }
        doc /* Save and restore FPU/SSE state eagerly with FXSAVE/XSAVE on every SMP context switch. */
    }

    requirement def <'VICTORIOS-SMP-007'> SmpSchedulerAndSysconf {
        @NormativeRef {
            'standard' = "IEEE Std 1003.1-2024";
            volume = "XSH";
            clause = "sysconf";
            normType = "shall";
        }
        doc /* Maintain per-CPU run queues, SMP-safe Futex queues, and accurate _SC_NPROCESSORS_CONF/_SC_NPROCESSORS_ONLN. */
    }
}
