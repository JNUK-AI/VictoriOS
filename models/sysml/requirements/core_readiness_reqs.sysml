package VictoriosCoreReadinessRequirements {
    doc /* Batched polling, large shared regions, descriptor passing, display handoff, input, and mount delegation requirements. */
    private import VictoriosNormativeRef::*;

    requirement def <'VICTORIOS-CORE-001'> BatchedSleepingMultiplexing {
        @NormativeRef {
            'standard' = "IEEE Std 1003.1-2024";
            volume = "XSH";
            clause = "poll / select";
            normType = "shall";
        }
        doc /* The `POSIX` multiplexing subsystem shall batch descriptor readiness queries and block unready callers without busy-spinning. */
    }

    requirement def <'VICTORIOS-CORE-001-01'> BatchedSleepingMultiplexingLeaf01 {
        @NormativeRef {
            'standard' = "IEEE Std 1003.1-2024";
            volume = "XSH";
            clause = "poll";
            normType = "shall";
        }
        doc /* The poll-batch module shall pack up to 64 descriptors per batch, translate readiness masks, and compute bounded sleep slices. */
    }

    requirement def <'VICTORIOS-CORE-001-02'> BatchedSleepingMultiplexingLeaf02 {
        @NormativeRef {
            'standard' = "VICTORIOS-SEC";
            volume = "IPC Protocol";
            clause = "VICTORIOS-CORE-001-02";
            normType = "shall";
        }
        doc /* The IPC service protocol shall define batched poll, ancillary socket, graphics, input, and mount-provider opcodes matching the system model. */
    }

    requirement def <'VICTORIOS-CORE-001-03'> BatchedSleepingMultiplexingLeaf03 {
        @NormativeRef {
            'standard' = "IEEE Std 1003.1-2024";
            volume = "XSH";
            clause = "poll";
            normType = "shall";
        }
        doc /* The `POSIX` poll handler shall evaluate batched descriptors in one request and wake sleeping futex waiters upon state transitions. */
    }

    requirement def <'VICTORIOS-CORE-001-04'> BatchedSleepingMultiplexingLeaf04 {
        @NormativeRef {
            'standard' = "IEEE Std 1003.1-2024";
            volume = "XSH";
            clause = "poll / ppoll / select / pselect";
            normType = "shall";
        }
        doc /* The C library multiplexing unit shall execute batched poll, ppoll, select, and pselect waits using futex sleep and signal masks. */
    }

    requirement def <'VICTORIOS-CORE-002'> LargeSharedRegionsAndScmRights {
        @NormativeRef {
            'standard' = "IEEE Std 1003.1-2024";
            volume = "XSH";
            clause = "mmap / sendmsg / recvmsg";
            normType = "shall";
        }
        doc /* The memory and socket subsystems shall support 256 MB shared regions, expanded mapping registries, and local descriptor passing. */
    }

    requirement def <'VICTORIOS-CORE-002-01'> LargeSharedRegionsAndScmRightsLeaf01 {
        @NormativeRef {
            'standard' = "VICTORIOS-SEC";
            volume = "Memory Management";
            clause = "VICTORIOS-CORE-002-01";
            normType = "shall";
        }
        doc /* The shared-region table shall manage up to 64 regions of 256 MB using an external frame pool with a 4 MB fallback. */
    }

    requirement def <'VICTORIOS-CORE-002-02'> LargeSharedRegionsAndScmRightsLeaf02 {
        @NormativeRef {
            'standard' = "VICTORIOS-SEC";
            volume = "Memory Management";
            clause = "VICTORIOS-CORE-002-02";
            normType = "shall";
        }
        doc /* The virtual-memory validation helpers shall enforce dynamic shared-region page ceilings up to 256 MB without integer overflow. */
    }

    requirement def <'VICTORIOS-CORE-002-03'> LargeSharedRegionsAndScmRightsLeaf03 {
        @NormativeRef {
            'standard' = "VICTORIOS-TCB";
            volume = "Assurance Boundary";
            clause = "VICTORIOS-TCB-005";
            normType = "shall";
        }
        doc /* The kernel shared-memory handlers shall reserve boot frame-pointer pools for 256 MB capabilities while preserving the 4 MB fallback. */
    }

    requirement def <'VICTORIOS-CORE-002-04'> LargeSharedRegionsAndScmRightsLeaf04 {
        @NormativeRef {
            'standard' = "IEEE Std 1003.1-2024";
            volume = "XSH";
            clause = "sendmsg / recvmsg";
            normType = "shall";
        }
        doc /* The ancillary-rights module shall validate control headers, bound transfers to eight descriptors, reject socket cycles, and track truncation. */
    }

    requirement def <'VICTORIOS-CORE-002-05'> LargeSharedRegionsAndScmRightsLeaf05 {
        @NormativeRef {
            'standard' = "IEEE Std 1003.1-2024";
            volume = "XSH";
            clause = "sendmsg / recvmsg";
            normType = "shall";
        }
        doc /* The `POSIX` ancillary-socket unit shall duplicate, queue, deliver, and reclaim in-flight descriptors across local Unix sockets without leaks. */
    }

    requirement def <'VICTORIOS-CORE-002-06'> LargeSharedRegionsAndScmRightsLeaf06 {
        @NormativeRef {
            'standard' = "IEEE Std 1003.1-2024";
            volume = "XSH";
            clause = "mmap / msync / mlock";
            normType = "shall";
        }
        doc /* The C library mapping registry shall track up to 512 active mappings and 64 shared file mappings per process. */
    }

    requirement def <'VICTORIOS-CORE-002-07'> LargeSharedRegionsAndScmRightsLeaf07 {
        @NormativeRef {
            'standard' = "IEEE Std 1003.1-2024";
            volume = "XBD";
            clause = "sys/socket.h";
            normType = "shall";
        }
        doc /* The socket header shall define `CMSG_NXTHDR`, `SCM_RIGHTS`, `MSG_CTRUNC`, and `MSG_CMSG_CLOEXEC` constants and macros for ancillary descriptor transfers. */
    }

    requirement def <'VICTORIOS-CORE-002-10'> LargeSharedRegionsAndScmRightsLeaf10 {
        @NormativeRef {
            'standard' = "VICTORIOS-SEC";
            volume = "Memory Management";
            clause = "VICTORIOS-CORE-002-10";
            normType = "shall";
        }
        doc /* The shared-region table shall reference-count capability handles atomically and reap backing frames only when the final capability is revoked. */
    }

    requirement def <'VICTORIOS-CORE-003'> FramebufferHandoffAndRawInput {
        @NormativeRef {
            'standard' = "VICTORIOS-SEC";
            volume = "Display and Input";
            clause = "VICTORIOS-CORE-003";
            normType = "shall";
        }
        doc /* The display and input subsystems shall provide zero-copy framebuffer handoff, raw key events, and auxiliary mouse decoding. */
    }

    requirement def <'VICTORIOS-CORE-003-01'> FramebufferHandoffAndRawInputLeaf01 {
        @NormativeRef {
            'standard' = "VICTORIOS-SEC";
            volume = "HAL";
            clause = "VICTORIOS-CORE-003-01";
            normType = "shall";
        }
        doc /* The input-event header shall define 16 B key, motion, button, and wheel records inside a bounded 256-entry ring buffer. */
    }

    requirement def <'VICTORIOS-CORE-003-02'> FramebufferHandoffAndRawInputLeaf02 {
        @NormativeRef {
            'standard' = "IBM PS/2";
            volume = "Technical Reference";
            clause = "Auxiliary Device";
            normType = "shall";
        }
        doc /* The mouse decoder shall initialise the auxiliary port, negotiate scroll-wheel packets, validate framing bits, and emit signed motion deltas. */
    }

    requirement def <'VICTORIOS-CORE-003-03'> FramebufferHandoffAndRawInputLeaf03 {
        @NormativeRef {
            'standard' = "UEFI 2.10";
            volume = "Protocols";
            clause = "Sec. 12.9";
            normType = "shall";
        }
        doc /* The framebuffer header shall define screen-geometry structures, pixel-format constants, and mode-handoff control codes for display servers. */
    }

    requirement def <'VICTORIOS-CORE-003-04'> FramebufferHandoffAndRawInputLeaf04 {
        @NormativeRef {
            'standard' = "VICTORIOS-SEC";
            volume = "C ABI";
            clause = "sys/input.h";
            normType = "shall";
        }
        doc /* The userspace input header shall define C-compatible 16 B event records, key states, button codes, and relative axes. */
    }

    requirement def <'VICTORIOS-CORE-003-05'> FramebufferHandoffAndRawInputLeaf05 {
        @NormativeRef {
            'standard' = "VICTORIOS-TCB";
            volume = "Assurance Boundary";
            clause = "VICTORIOS-TCB-005";
            normType = "shall";
        }
        doc /* The driver display-input unit shall multiplex keyboard and mouse packets, delegate non-grantable framebuffer capabilities, and restore terminal rendering. */
    }

    requirement def <'VICTORIOS-CORE-003-06'> FramebufferHandoffAndRawInputLeaf06 {
        @NormativeRef {
            'standard' = "VICTORIOS-TCB";
            volume = "Assurance Boundary";
            clause = "VICTORIOS-TCB-005";
            normType = "shall";
        }
        doc /* The VFS device-forwarding unit shall route framebuffer capability requests, graphics-mode controls, and input-ring reads to the driver server. */
    }

    requirement def <'VICTORIOS-CORE-003-07'> FramebufferHandoffAndRawInputLeaf07 {
        @NormativeRef {
            'standard' = "IEEE Std 1003.1-2024";
            volume = "XSH";
            clause = "open / read / poll / mmap";
            normType = "shall";
        }
        doc /* The `POSIX` device unit shall expose `/dev/fb0` and `/dev/input0` descriptors, enforce access checks, and release graphics ownership upon exit. */
    }

    requirement def <'VICTORIOS-CORE-004'> ExternalVfsMountProviders {
        @NormativeRef {
            'standard' = "VICTORIOS-SEC";
            volume = "Filesystem";
            clause = "VICTORIOS-CORE-004";
            normType = "shall";
        }
        doc /* The filesystem subsystem shall delegate mounted path hierarchies to privileged Ring-3 provider daemons with deadlock and disconnect guards. */
    }

    requirement def <'VICTORIOS-CORE-004-01'> ExternalVfsMountProvidersLeaf01 {
        @NormativeRef {
            'standard' = "VICTORIOS-SEC";
            volume = "Filesystem";
            clause = "VICTORIOS-CORE-004-01";
            normType = "shall";
        }
        doc /* The mount-provider module shall match longest normalised prefixes, strip mount roots, bound eight active mounts, and reject self-recursive calls. */
    }

    requirement def <'VICTORIOS-CORE-004-02'> ExternalVfsMountProvidersLeaf02 {
        @NormativeRef {
            'standard' = "VICTORIOS-SEC";
            volume = "C ABI";
            clause = "sys/mount.h";
            normType = "shall";
        }
        doc /* The mount header shall define provider request opcodes, reply records, mount flags, and `mount_provider` and `umount2` prototypes. */
    }

    requirement def <'VICTORIOS-CORE-004-03'> ExternalVfsMountProvidersLeaf03 {
        @NormativeRef {
            'standard' = "VICTORIOS-TCB";
            volume = "Assurance Boundary";
            clause = "VICTORIOS-TCB-005";
            normType = "shall";
        }
        doc /* The VFS mount-provider unit shall register root-owned mount prefixes, forward path and handle operations, and clear disconnected mounts cleanly. */
    }

    requirement def <'VICTORIOS-CORE-004-04'> ExternalVfsMountProvidersLeaf04 {
        @NormativeRef {
            'standard' = "VICTORIOS-TCB";
            volume = "Assurance Boundary";
            clause = "VICTORIOS-TCB-005";
            normType = "shall";
        }
        doc /* The `POSIX` mount unit shall allocate pollable provider descriptors, map shared transfer buffers, wake sleeping clients, and unmount upon exit. */
    }

    requirement def <'VICTORIOS-CORE-004-05'> ExternalVfsMountProvidersLeaf05 {
        @NormativeRef {
            'standard' = "VICTORIOS-TCB";
            volume = "Assurance Boundary";
            clause = "VICTORIOS-TCB-005";
            normType = "shall";
        }
        doc /* The C library mount wrapper shall validate mount paths and marshal `mount_provider` and `umount2` calls to the `POSIX` server. */
    }

    requirement def <'VICTORIOS-CORE-005'> CoreReadinessVerificationAndFuzzing {
        @NormativeRef {
            'standard' = "VICTORIOS-SEC";
            volume = "Verification";
            clause = "VICTORIOS-CORE-005";
            normType = "shall";
        }
        doc /* The verification and fuzzing suites shall validate batched polling, ancillary rights, display input, and mount delegation against memory defects. */
    }

    requirement def <'VICTORIOS-CORE-005-01'> CoreReadinessVerificationAndFuzzingLeaf01 {
        @NormativeRef {
            'standard' = "VICTORIOS-SEC";
            volume = "Verification";
            clause = "VICTORIOS-CORE-005-01";
            normType = "shall";
        }
        doc /* The core fuzzer shall exercise poll-batch marshalling, ancillary-rights parsing, mouse packet decoding, and mount-prefix matching under sanitiser instrumentation. */
    }

    requirement def <'VICTORIOS-CORE-005-02'> CoreReadinessVerificationAndFuzzingLeaf02 {
        @NormativeRef {
            'standard' = "VICTORIOS-SEC";
            volume = "Verification";
            clause = "VICTORIOS-CORE-005-02";
            normType = "shall";
        }
        doc /* The host test suite shall verify boundary conditions, overflow guards, and rollback invariants across all core readiness modules. */
    }

    requirement def <'VICTORIOS-CORE-005-03'> CoreReadinessVerificationAndFuzzingLeaf03 {
        @NormativeRef {
            'standard' = "VICTORIOS-SEC";
            volume = "Verification";
            clause = "VICTORIOS-CORE-005-03";
            normType = "shall";
        }
        doc /* The Ring-3 userland smoke test shall verify sleeping poll wake-ups, 16 MB shared mappings, descriptor passing, and mounted providers. */
    }
}
