package VictoriosIronDukeRequirements {
    doc /* Iron Duke copy-on-write filesystem integration requirements for VictoriOS. */
    private import VictoriosNormativeRef::*;

    requirement def <'VICTORIOS-IRONDUKE-001'> IronDukeSubmoduleIntegration {
        @NormativeRef {
            'standard' = "VICTORIOS-SEC";
            volume = "Filesystem";
            clause = "VICTORIOS-IRONDUKE-001";
            normType = "shall";
        }
        doc /* The build and verification system shall integrate the Iron Duke submodule under external/fs/ironduke without breaking VictoriOS quality gates. */
    }

    requirement def <'VICTORIOS-IRONDUKE-001-01'> IronDukeCmakeInterfaceLeaf01 {
        @NormativeRef {
            'standard' = "VICTORIOS-SEC";
            volume = "Filesystem";
            clause = "VICTORIOS-IRONDUKE-001-01";
            normType = "shall";
        }
        doc /* The CMake configuration shall expose external/fs/ironduke headers as an interface target and fail closed when VICTORIOS_ENABLE_IRONDUKE lacks an initialised submodule. */
    }

    requirement def <'VICTORIOS-IRONDUKE-001-02'> IronDukeVanguardIsolationLeaf02 {
        @NormativeRef {
            'standard' = "VICTORIOS-SEC";
            volume = "Filesystem";
            clause = "VICTORIOS-IRONDUKE-001-02";
            normType = "shall";
        }
        doc /* The Vanguard configuration shall add external/fs/ironduke/include to compiler include paths while isolating upstream submodule sources from VictoriOS recursive sweeps. */
    }

    requirement def <'VICTORIOS-IRONDUKE-001-03'> IronDukeArchitectureWiringLeaf03 {
        @NormativeRef {
            'standard' = "VICTORIOS-SEC";
            volume = "Filesystem";
            clause = "VICTORIOS-IRONDUKE-001-03";
            normType = "shall";
        }
        doc /* The system architecture model shall wire the Iron Duke server and external submodule boundary into VictoriOS without introducing DAG cycles. */
    }

    requirement def <'VICTORIOS-IRONDUKE-002'> IronDukeIpcAndProvisioning {
        @NormativeRef {
            'standard' = "VICTORIOS-SEC";
            volume = "Filesystem";
            clause = "VICTORIOS-IRONDUKE-002";
            normType = "shall";
        }
        doc /* The kernel, block, and init servers shall provision isolated IPC channels, multi-drive block routing, and bounded supervision for ironduke.elf. */
    }

    requirement def <'VICTORIOS-IRONDUKE-002-01'> IronDukeIpcProtocolLeaf01 {
        @NormativeRef {
            'standard' = "VICTORIOS-SEC";
            volume = "Filesystem";
            clause = "VICTORIOS-IRONDUKE-002-01";
            normType = "shall";
        }
        doc /* The IPC protocol header shall define Iron Duke buffer addresses, badge constants, and the VfsOp::IronDukeCtl opcode within existing wire bounds. */
    }

    requirement def <'VICTORIOS-IRONDUKE-002-02'> IronDukeBlkMultiClientLeaf02 {
        @NormativeRef {
            'standard' = "VICTORIOS-SEC";
            volume = "Filesystem";
            clause = "VICTORIOS-IRONDUKE-002-02";
            normType = "shall";
        }
        doc /* The block server shall demultiplex caller badges onto separate 8192 B buffers and route raw Iron Duke transfers by explicit AHCI port. */
    }

    requirement def <'VICTORIOS-IRONDUKE-002-03'> IronDukeKernelProvisionLeaf03 {
        @NormativeRef {
            'standard' = "VICTORIOS-SEC";
            volume = "Filesystem";
            clause = "VICTORIOS-IRONDUKE-002-03";
            normType = "shall";
        }
        doc /* The kernel boot loader shall mint endpoints, shared frames, and optional ironduke.boot capabilities for ironduke.elf while skipping absent modules cleanly. */
    }

    requirement def <'VICTORIOS-IRONDUKE-002-04'> IronDukeInitSupervisionLeaf04 {
        @NormativeRef {
            'standard' = "VICTORIOS-SEC";
            volume = "Filesystem";
            clause = "VICTORIOS-IRONDUKE-002-04";
            normType = "shall";
        }
        doc /* The init server shall register ironduke.elf when present and supervise abnormal exits within bounded restart limits. */
    }

    requirement def <'VICTORIOS-IRONDUKE-003'> IronDukeRing3ServerAndVfsBridge {
        @NormativeRef {
            'standard' = "VICTORIOS-SEC";
            volume = "Filesystem";
            clause = "VICTORIOS-IRONDUKE-003";
            normType = "shall";
        }
        doc /* The Ring-3 Iron Duke server and VFS bridge shall serve verified POSIX mounts, rootfs handoff, and extended storage operations under SMP. */
    }

    requirement def <'VICTORIOS-IRONDUKE-003-01'> IronDukeBridgeOpsHeaderLeaf01 {
        @NormativeRef {
            'standard' = "VICTORIOS-SEC";
            volume = "Filesystem";
            clause = "VICTORIOS-IRONDUKE-003-01";
            normType = "shall";
        }
        doc /* The Iron Duke bridge header shall translate mount prefixes, handle indices, error codes, and IPC credentials within fixed bounds. */
    }

    requirement def <'VICTORIOS-IRONDUKE-003-02'> IronDukeBlkTransportLeaf02 {
        @NormativeRef {
            'standard' = "VICTORIOS-SEC";
            volume = "Filesystem";
            clause = "VICTORIOS-IRONDUKE-003-02";
            normType = "shall";
        }
        doc /* The Iron Duke block transport shall issue eight-sector 4096 B transfers and explicit flush barriers to blk.elf with bounded retry. */
    }

    requirement def <'VICTORIOS-IRONDUKE-003-03'> IronDukeSmpServerMainLeaf03 {
        @NormativeRef {
            'standard' = "VICTORIOS-SEC";
            volume = "Filesystem";
            clause = "VICTORIOS-IRONDUKE-003-03";
            normType = "shall";
        }
        doc /* The Iron Duke server shall run up to four SMP workers over 8192 B IPC frames under monotonic lock ranks. */
    }

    requirement def <'VICTORIOS-IRONDUKE-003-04'> IronDukeFrameDispatcherLeaf04 {
        @NormativeRef {
            'standard' = "VICTORIOS-SEC";
            volume = "Filesystem";
            clause = "VICTORIOS-IRONDUKE-003-04";
            normType = "shall";
        }
        doc /* The Iron Duke dispatcher shall authenticate shared frames, execute IronDukeOp mutations atomically, and export read-only 4 MB tensor windows. */
    }

    requirement def <'VICTORIOS-IRONDUKE-003-05'> VfsIronDukeMountBridgeLeaf05 {
        @NormativeRef {
            'standard' = "VICTORIOS-SEC";
            volume = "Filesystem";
            clause = "VICTORIOS-IRONDUKE-003-05";
            normType = "shall";
        }
        doc /* The VFS Iron Duke bridge shall route /mnt/ironduke, rootfs handoff, and /dev/ironduke control calls with fail-closed disconnect recovery. */
    }

    requirement def <'VICTORIOS-IRONDUKE-004'> IronDukeUefiVerifiedBoot {
        @NormativeRef {
            'standard' = "VICTORIOS-SEC";
            volume = "Boot";
            clause = "VICTORIOS-IRONDUKE-004";
            normType = "shall";
        }
        doc /* The UEFI bootloader shall discover Iron Duke GPT partitions, Merkle-verify boot artefacts with fallback, and emit the 4096 B rootfs handoff module. */
    }

    requirement def <'VICTORIOS-IRONDUKE-004-01'> IronDukeUefiTypesLeaf01 {
        @NormativeRef {
            'standard' = "VICTORIOS-SEC";
            volume = "Boot";
            clause = "VICTORIOS-IRONDUKE-004-01";
            normType = "shall";
        }
        doc /* The UEFI types header shall declare read-only Block I/O protocol structures and optional Iron Duke boot-module table entries. */
    }

    requirement def <'VICTORIOS-IRONDUKE-004-02'> IronDukeUefiBootUnitLeaf02 {
        @NormativeRef {
            'standard' = "VICTORIOS-SEC";
            volume = "Boot";
            clause = "VICTORIOS-IRONDUKE-004-02";
            normType = "shall";
        }
        doc /* The UEFI Iron Duke boot unit shall read GPT partitions without disk writes and halt fail-closed when all Boot Environments fail. */
    }

    requirement def <'VICTORIOS-IRONDUKE-004-03'> IronDukeUefiMainLeaf03 {
        @NormativeRef {
            'standard' = "VICTORIOS-SEC";
            volume = "Boot";
            clause = "VICTORIOS-IRONDUKE-004-03";
            normType = "shall";
        }
        doc /* The UEFI bootloader main unit shall boot verified Iron Duke images when ESP configuration selects them and preserve ESP boot otherwise. */
    }

    requirement def <'VICTORIOS-IRONDUKE-004-04'> IronDukeUefiTcg2MeasureLeaf04 {
        @NormativeRef {
            'standard' = "VICTORIOS-SEC";
            volume = "Boot";
            clause = "VICTORIOS-IRONDUKE-004-04";
            normType = "shall";
        }
        doc /* The UEFI verified boot unit shall extend TCG2 PCR banks with the Iron Duke root digest and handoff module before ExitBootServices. */
    }

    requirement def <'VICTORIOS-IRONDUKE-006'> IronDukeVerificationAndQemuGates {
        @NormativeRef {
            'standard' = "VICTORIOS-SEC";
            volume = "Verification";
            clause = "VICTORIOS-IRONDUKE-006";
            normType = "shall";
        }
        doc /* The verification suites shall prove Iron Duke bridge safety formally and validate secondary mounts and UEFI rootfs boot inside QEMU. */
    }

    requirement def <'VICTORIOS-IRONDUKE-006-01'> IronDukeFormalProofsLeaf01 {
        @NormativeRef {
            'standard' = "VICTORIOS-SEC";
            volume = "Verification";
            clause = "VICTORIOS-IRONDUKE-006-01";
            normType = "shall";
        }
        doc /* The formal verification suite shall prove bridge arithmetic, lock-rank ordering, and vacuity-checked memory safety via Z3, TLA+, and ESBMC. */
    }

    requirement def <'VICTORIOS-IRONDUKE-006-02'> IronDukeFuzzTargetLeaf02 {
        @NormativeRef {
            'standard' = "VICTORIOS-SEC";
            volume = "Verification";
            clause = "VICTORIOS-IRONDUKE-006-02";
            normType = "shall";
        }
        doc /* The fuzz target shall exercise Iron Duke bridge codecs under ASan, UBSan, and unsigned-integer-overflow across at least 5000 libFuzzer runs. */
    }

    requirement def <'VICTORIOS-IRONDUKE-006-03'> IronDukeQemuMountTestLeaf03 {
        @NormativeRef {
            'standard' = "VICTORIOS-SEC";
            volume = "Verification";
            clause = "VICTORIOS-IRONDUKE-006-03";
            normType = "shall";
        }
        doc /* The QEMU Iron Duke suite shall verify secondary /mnt/ironduke mounts alongside ext2 under single-core and four-core SMP boots within 180 s. */
    }

    requirement def <'VICTORIOS-IRONDUKE-006-04'> IronDukeQemuBootTestLeaf04 {
        @NormativeRef {
            'standard' = "VICTORIOS-SEC";
            volume = "Verification";
            clause = "VICTORIOS-IRONDUKE-006-04";
            normType = "shall";
        }
        doc /* The QEMU boot test shall validate opt-in UEFI GPT rootfs handoff, Boot Environment fallback, and tampered-volume halts within 180 s. */
    }
}
