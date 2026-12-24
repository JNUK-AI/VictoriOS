package VictoriosServerRequirements {
    doc /* Isolation, supervision, and safety requirements for Ring-3 system servers. */
    private import VictoriosNormativeRef::*;

    requirement def <'VICTORIOS-SRV-INIT-001'> InitServerSupervision {
        @NormativeRef {
            'standard' = "VICTORIOS-SEC";
            volume = "Userspace";
            clause = "VICTORIOS-SRV-INIT-001";
            normType = "shall";
        }
        doc /* The init server shall mint minimal capabilities and supervise servers with bounded restarts. */
    }

    requirement def <'VICTORIOS-SRV-VFS-001'> VfsPathnameAndDacSafety {
        @NormativeRef {
            'standard' = "IEEE Std 1003.1-2024";
            volume = "XBD";
            clause = "Sec. 4.16";
            normType = "shall";
        }
        doc /* The filesystem server shall enforce bounded paths, access checks, and safe write-back flushing. */
    }

    requirement def <'VICTORIOS-SRV-POSIX-001'> PosixServerStateMachines {
        @NormativeRef {
            'standard' = "IEEE Std 1003.1-2024";
            volume = "XSH";
            clause = "Sec. 2.4";
            normType = "shall";
        }
        doc /* The system server shall validate process identifiers, shared memory, locks, and terminal state. */
    }

    requirement def <'VICTORIOS-SRV-NET-001'> NetServerProtocolSafety {
        @NormativeRef {
            'standard' = "IEEE Std 1003.1-2024";
            volume = "XSH";
            clause = "Sec. 2.10";
            normType = "shall";
        }
        doc /* The network server shall validate sockets, local bypasses, packet headers, and device bounds. */
    }

    requirement def <'VICTORIOS-SRV-BLK-001'> BlkServerAhciSafety {
        @NormativeRef {
            'standard' = "VICTORIOS-SEC";
            volume = "Userspace";
            clause = "VICTORIOS-SRV-BLK-001";
            normType = "shall";
        }
        doc /* The block server shall enforce disk block bounds, buffer isolation, and cache flushes. */
    }

    requirement def <'VICTORIOS-SRV-DRV-001'> DrvServerHardwareIsolation {
        @NormativeRef {
            'standard' = "VICTORIOS-SEC";
            volume = "Userspace";
            clause = "VICTORIOS-SRV-DRV-001";
            normType = "shall";
        }
        doc /* The driver server shall restrict port input-output, serial console, clock, and ramdisk access. */
    }

    requirement def <'VICTORIOS-SRV-VFS-001-01'> VfsPathnameAndDacSafetyLeaf01 {
        @NormativeRef {
            'standard' = "IEEE Std 1003.1-2024";
            volume = "XBD";
            clause = "Sec. 4.16";
            normType = "shall";
        }
        doc /* Component leaf 01 shall enforce VICTORIOS-SRV-VFS-001 rules for its assigned source file. */
    }

    requirement def <'VICTORIOS-SRV-VFS-001-02'> VfsPathnameAndDacSafetyLeaf02 {
        @NormativeRef {
            'standard' = "IEEE Std 1003.1-2024";
            volume = "XBD";
            clause = "Sec. 4.16";
            normType = "shall";
        }
        doc /* Component leaf 02 shall enforce VICTORIOS-SRV-VFS-001 rules for its assigned source file. */
    }

    requirement def <'VICTORIOS-SRV-VFS-001-03'> VfsPathnameAndDacSafetyLeaf03 {
        @NormativeRef {
            'standard' = "IEEE Std 1003.1-2024";
            volume = "XBD";
            clause = "Sec. 4.16";
            normType = "shall";
        }
        doc /* Component leaf 03 shall enforce VICTORIOS-SRV-VFS-001 rules for its assigned source file. */
    }

    requirement def <'VICTORIOS-SRV-VFS-001-04'> VfsPathnameAndDacSafetyLeaf04 {
        @NormativeRef {
            'standard' = "IEEE Std 1003.1-2024";
            volume = "XBD";
            clause = "Sec. 4.16";
            normType = "shall";
        }
        doc /* Component leaf 04 shall enforce VICTORIOS-SRV-VFS-001 rules for its assigned source file. */
    }

    requirement def <'VICTORIOS-SRV-VFS-001-05'> VfsPathnameAndDacSafetyLeaf05 {
        @NormativeRef {
            'standard' = "IEEE Std 1003.1-2024";
            volume = "XBD";
            clause = "Sec. 4.16";
            normType = "shall";
        }
        doc /* Component leaf 05 shall enforce VICTORIOS-SRV-VFS-001 rules for its assigned source file. */
    }

    requirement def <'VICTORIOS-SRV-VFS-001-06'> VfsPathnameAndDacSafetyLeaf06 {
        @NormativeRef {
            'standard' = "IEEE Std 1003.1-2024";
            volume = "XBD";
            clause = "Sec. 4.16";
            normType = "shall";
        }
        doc /* Component leaf 06 shall enforce VICTORIOS-SRV-VFS-001 rules for its assigned source file. */
    }

    requirement def <'VICTORIOS-SRV-VFS-001-07'> VfsPathnameAndDacSafetyLeaf07 {
        @NormativeRef {
            'standard' = "IEEE Std 1003.1-2024";
            volume = "XBD";
            clause = "Sec. 4.16";
            normType = "shall";
        }
        doc /* Component leaf 07 shall enforce VICTORIOS-SRV-VFS-001 rules for its assigned source file. */
    }

    requirement def <'VICTORIOS-SRV-POSIX-001-01'> PosixServerStateMachinesLeaf01 {
        @NormativeRef {
            'standard' = "IEEE Std 1003.1-2024";
            volume = "XSH";
            clause = "Sec. 2.4";
            normType = "shall";
        }
        doc /* Component leaf 01 shall enforce VICTORIOS-SRV-POSIX-001 rules for its assigned source file. */
    }

    requirement def <'VICTORIOS-SRV-POSIX-001-02'> PosixServerStateMachinesLeaf02 {
        @NormativeRef {
            'standard' = "IEEE Std 1003.1-2024";
            volume = "XSH";
            clause = "Sec. 2.4";
            normType = "shall";
        }
        doc /* Component leaf 02 shall enforce VICTORIOS-SRV-POSIX-001 rules for its assigned source file. */
    }

    requirement def <'VICTORIOS-SRV-POSIX-001-03'> PosixServerStateMachinesLeaf03 {
        @NormativeRef {
            'standard' = "IEEE Std 1003.1-2024";
            volume = "XSH";
            clause = "Sec. 2.4";
            normType = "shall";
        }
        doc /* Component leaf 03 shall enforce VICTORIOS-SRV-POSIX-001 rules for its assigned source file. */
    }

    requirement def <'VICTORIOS-SRV-POSIX-001-04'> PosixServerStateMachinesLeaf04 {
        @NormativeRef {
            'standard' = "IEEE Std 1003.1-2024";
            volume = "XSH";
            clause = "Sec. 2.4";
            normType = "shall";
        }
        doc /* Component leaf 04 shall enforce VICTORIOS-SRV-POSIX-001 rules for its assigned source file. */
    }

    requirement def <'VICTORIOS-SRV-POSIX-001-05'> PosixServerStateMachinesLeaf05 {
        @NormativeRef {
            'standard' = "IEEE Std 1003.1-2024";
            volume = "XSH";
            clause = "Sec. 2.4";
            normType = "shall";
        }
        doc /* Component leaf 05 shall enforce VICTORIOS-SRV-POSIX-001 rules for its assigned source file. */
    }

    requirement def <'VICTORIOS-SRV-POSIX-001-06'> PosixServerStateMachinesLeaf06 {
        @NormativeRef {
            'standard' = "IEEE Std 1003.1-2024";
            volume = "XSH";
            clause = "Sec. 2.4";
            normType = "shall";
        }
        doc /* Component leaf 06 shall enforce VICTORIOS-SRV-POSIX-001 rules for its assigned source file. */
    }

    requirement def <'VICTORIOS-SRV-POSIX-001-07'> PosixServerStateMachinesLeaf07 {
        @NormativeRef {
            'standard' = "IEEE Std 1003.1-2024";
            volume = "XSH";
            clause = "Sec. 2.4";
            normType = "shall";
        }
        doc /* Component leaf 07 shall enforce VICTORIOS-SRV-POSIX-001 rules for its assigned source file. */
    }

    requirement def <'VICTORIOS-SRV-POSIX-001-08'> PosixServerStateMachinesLeaf08 {
        @NormativeRef {
            'standard' = "IEEE Std 1003.1-2024";
            volume = "XSH";
            clause = "Sec. 2.4";
            normType = "shall";
        }
        doc /* Component leaf 08 shall enforce VICTORIOS-SRV-POSIX-001 rules for its assigned source file. */
    }

    requirement def <'VICTORIOS-SRV-NET-001-01'> NetServerProtocolSafetyLeaf01 {
        @NormativeRef {
            'standard' = "IEEE Std 1003.1-2024";
            volume = "XSH";
            clause = "Sec. 2.10";
            normType = "shall";
        }
        doc /* Component leaf 01 shall enforce VICTORIOS-SRV-NET-001 rules for its assigned source file. */
    }

    requirement def <'VICTORIOS-SRV-NET-001-02'> NetServerProtocolSafetyLeaf02 {
        @NormativeRef {
            'standard' = "IEEE Std 1003.1-2024";
            volume = "XSH";
            clause = "Sec. 2.10";
            normType = "shall";
        }
        doc /* Component leaf 02 shall enforce VICTORIOS-SRV-NET-001 rules for its assigned source file. */
    }

    requirement def <'VICTORIOS-SRV-NET-001-03'> NetServerProtocolSafetyLeaf03 {
        @NormativeRef {
            'standard' = "IEEE Std 1003.1-2024";
            volume = "XSH";
            clause = "Sec. 2.10";
            normType = "shall";
        }
        doc /* Component leaf 03 shall enforce VICTORIOS-SRV-NET-001 rules for its assigned source file. */
    }

    requirement def <'VICTORIOS-SRV-NET-001-04'> NetServerProtocolSafetyLeaf04 {
        @NormativeRef {
            'standard' = "IEEE Std 1003.1-2024";
            volume = "XSH";
            clause = "Sec. 2.10";
            normType = "shall";
        }
        doc /* Component leaf 04 shall enforce VICTORIOS-SRV-NET-001 rules for its assigned source file. */
    }

    requirement def <'VICTORIOS-SRV-NET-001-05'> NetServerProtocolSafetyLeaf05 {
        @NormativeRef {
            'standard' = "IEEE Std 1003.1-2024";
            volume = "XSH";
            clause = "Sec. 2.10";
            normType = "shall";
        }
        doc /* Component leaf 05 shall enforce VICTORIOS-SRV-NET-001 rules for its assigned source file. */
    }

    requirement def <'VICTORIOS-SRV-NET-001-06'> NetServerProtocolSafetyLeaf06 {
        @NormativeRef {
            'standard' = "IEEE Std 1003.1-2024";
            volume = "XSH";
            clause = "Sec. 2.10";
            normType = "shall";
        }
        doc /* Component leaf 06 shall enforce VICTORIOS-SRV-NET-001 rules for its assigned source file. */
    }

    requirement def <'VICTORIOS-SRV-NET-001-07'> NetServerProtocolSafetyLeaf07 {
        @NormativeRef {
            'standard' = "IEEE Std 1003.1-2024";
            volume = "XSH";
            clause = "Sec. 2.10";
            normType = "shall";
        }
        doc /* Component leaf 07 shall enforce VICTORIOS-SRV-NET-001 rules for its assigned source file. */
    }

    requirement def <'VICTORIOS-SRV-BLK-001-01'> BlkServerAhciSafetyLeaf01 {
        @NormativeRef {
            'standard' = "VICTORIOS-SEC";
            volume = "Userspace";
            clause = "VICTORIOS-SRV-BLK-001";
            normType = "shall";
        }
        doc /* Component leaf 01 shall enforce VICTORIOS-SRV-BLK-001 rules for its assigned source file. */
    }

    requirement def <'VICTORIOS-SRV-BLK-001-02'> BlkServerAhciSafetyLeaf02 {
        @NormativeRef {
            'standard' = "VICTORIOS-SEC";
            volume = "Userspace";
            clause = "VICTORIOS-SRV-BLK-001";
            normType = "shall";
        }
        doc /* Component leaf 02 shall enforce VICTORIOS-SRV-BLK-001 rules for its assigned source file. */
    }

    requirement def <'VICTORIOS-SRV-DRV-001-01'> DrvServerHardwareIsolationLeaf01 {
        @NormativeRef {
            'standard' = "VICTORIOS-SEC";
            volume = "Userspace";
            clause = "VICTORIOS-SRV-DRV-001";
            normType = "shall";
        }
        doc /* Component leaf 01 shall enforce VICTORIOS-SRV-DRV-001 rules for its assigned source file. */
    }

    requirement def <'VICTORIOS-SRV-DRV-001-02'> DrvServerHardwareIsolationLeaf02 {
        @NormativeRef {
            'standard' = "VICTORIOS-SEC";
            volume = "Userspace";
            clause = "VICTORIOS-SRV-DRV-001";
            normType = "shall";
        }
        doc /* Component leaf 02 shall enforce VICTORIOS-SRV-DRV-001 rules for its assigned source file. */
    }

    requirement def <'VICTORIOS-SRV-DRV-001-03'> DrvServerHardwareIsolationLeaf03 {
        @NormativeRef {
            'standard' = "VICTORIOS-SEC";
            volume = "Userspace";
            clause = "VICTORIOS-SRV-DRV-001";
            normType = "shall";
        }
        doc /* Component leaf 03 shall enforce VICTORIOS-SRV-DRV-001 rules for its assigned source file. */
    }
}
