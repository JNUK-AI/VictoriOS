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
        doc /* Mint minimal capabilities in init.elf, enforce boot order, and supervise Milestone-6 servers with bounded exponential-backoff restarts. */
    }

    requirement def <'VICTORIOS-SRV-VFS-001'> VfsPathnameAndDacSafety {
        @NormativeRef {
            'standard' = "IEEE Std 1003.1-2024";
            volume = "XBD";
            clause = "Sec. 4.16";
            normType = "shall";
        }
        doc /* Enforce bounded pathname resolution, directory search DAC checks, subtree rename updates, Ext2Fs chroot symlink confinement, and pipe/FIFO/symlink invariants. */
    }

    requirement def <'VICTORIOS-SRV-POSIX-001'> PosixServerStateMachines {
        @NormativeRef {
            'standard' = "IEEE Std 1003.1-2024";
            volume = "XSH";
            clause = "Sec. 2.4";
            normType = "shall";
        }
        doc /* Verify ProcessTable PID recycling, CSPRNG fork tokens, 24-bit /proc PIDs, 4 MiB SHM, VFS-authenticated FcntlLock, exec resets, exit teardown, PTY, and MQ/sem refcounts. */
    }

    requirement def <'VICTORIOS-SRV-NET-001'> NetServerProtocolSafety {
        @NormativeRef {
            'standard' = "IEEE Std 1003.1-2024";
            volume = "XSH";
            clause = "Sec. 2.10";
            normType = "shall";
        }
        doc /* Verify net.elf sockets, cross-UID SO_REUSEADDR prevention, AF_UNIX DAC, socketpair raw rejection, RFC 6528 TCP ISNs, DNS validation, and e1000 DMA bounds. */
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
