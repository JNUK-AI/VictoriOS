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
        doc /* Mint minimal capabilities in init.elf, enforce boot order, and restart faulted net.elf or drv.elf servers. */
    }

    requirement def <'VICTORIOS-SRV-VFS-001'> VfsPathnameAndDacSafety {
        @NormativeRef {
            'standard' = "IEEE Std 1003.1-2024";
            volume = "XBD";
            clause = "Sec. 4.16";
            normType = "shall";
        }
        doc /* Enforce bounded pathname resolution, DAC checks, Ext2Fs/TarArchive parsing, and pipe/FIFO/symlink invariants. */
    }

    requirement def <'VICTORIOS-SRV-POSIX-001'> PosixServerStateMachines {
        @NormativeRef {
            'standard' = "IEEE Std 1003.1-2024";
            volume = "XSH";
            clause = "Sec. 2.4";
            normType = "shall";
        }
        doc /* Verify ProcessTable, FdTable, FileLockTable, PTY, SysV IPC, POSIX MQ, and job-control state transitions. */
    }

    requirement def <'VICTORIOS-SRV-NET-001'> NetServerProtocolSafety {
        @NormativeRef {
            'standard' = "IEEE Std 1003.1-2024";
            volume = "XSH";
            clause = "Sec. 2.10";
            normType = "shall";
        }
        doc /* Verify net.elf socket state transitions, e1000 DMA/MMIO bounds, and NetProtocols parser safety. */
    }

    requirement def <'VICTORIOS-SRV-BLK-001'> BlkServerAhciSafety {
        @NormativeRef {
            'standard' = "VICTORIOS-SEC";
            volume = "Userspace";
            clause = "VICTORIOS-SRV-BLK-001";
            normType = "shall";
        }
        doc /* Enforce blk.elf AHCI LBA bounds, DMA buffer isolation, and cache flush semantics. */
    }

    requirement def <'VICTORIOS-SRV-DRV-001'> DrvServerHardwareIsolation {
        @NormativeRef {
            'standard' = "VICTORIOS-SEC";
            volume = "Userspace";
            clause = "VICTORIOS-SRV-DRV-001";
            normType = "shall";
        }
        doc /* Enforce capability-bounded PortIo, COM1 serial console, CMOS RTC, and read-only ramdisk access in drv.elf. */
    }
}
