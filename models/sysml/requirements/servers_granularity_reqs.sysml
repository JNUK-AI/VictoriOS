package VictoriosServersGranularityRequirements {
    doc /* Granular leaf requirements covering core Ring-3 server C++ symbols for strict traceability closure. */
    private import VictoriosNormativeRef::*;

    requirement def <'VICTORIOS-CORE-003-08'> DrvFbInputGranLeaf01 {
        @NormativeRef {
            'standard' = "VICTORIOS-SEC";
            volume = "Display";
            clause = "VICTORIOS-CORE-003-08";
            normType = "shall";
        }
        doc /* The driver framebuffer-input unit shall route input events and coordinate display mode transitions safely. */
    }

    requirement def <'VICTORIOS-SRV-DRV-001-04'> DrvInternalGranLeaf01 {
        @NormativeRef {
            'standard' = "VICTORIOS-SEC";
            volume = "Driver Server";
            clause = "VICTORIOS-SRV-DRV-001-04";
            normType = "shall";
        }
        doc /* The driver internal header shall declare shared device state, endpoint slots, and dispatch helper signatures. */
    }

    requirement def <'VICTORIOS-SRV-DRV-001-05'> DrvMainGranLeaf01 {
        @NormativeRef {
            'standard' = "VICTORIOS-SEC";
            volume = "Driver Server";
            clause = "VICTORIOS-SRV-DRV-001-05";
            normType = "shall";
        }
        doc /* The driver server main unit shall initialise hardware console services and dispatch client device requests. */
    }

    requirement def <'VICTORIOS-ABI-001-15'> SyscallStubsGranLeaf01 {
        @NormativeRef {
            'standard' = "VICTORIOS-SEC";
            volume = "Syscall ABI";
            clause = "VICTORIOS-ABI-001-15";
            normType = "shall";
        }
        doc /* The Ring-3 syscall wrapper header shall expose thread, process, and debugging invocation stubs. */
    }

    requirement def <'VICTORIOS-ABI-001-16'> SyscallStubsGranLeaf02 {
        @NormativeRef {
            'standard' = "VICTORIOS-SEC";
            volume = "Syscall ABI";
            clause = "VICTORIOS-ABI-001-16";
            normType = "shall";
        }
        doc /* The Ring-3 syscall wrapper header shall expose IPC rendezvous, reply, and capability transfer stubs. */
    }

    requirement def <'VICTORIOS-ABI-001-17'> SyscallStubsGranLeaf03 {
        @NormativeRef {
            'standard' = "VICTORIOS-SEC";
            volume = "Syscall ABI";
            clause = "VICTORIOS-ABI-001-17";
            normType = "shall";
        }
        doc /* The Ring-3 syscall wrapper header shall expose virtual memory mapping, protection, and shared-frame stubs. */
    }

    requirement def <'VICTORIOS-ABI-001-18'> SyscallStubsGranLeaf04 {
        @NormativeRef {
            'standard' = "VICTORIOS-SEC";
            volume = "Syscall ABI";
            clause = "VICTORIOS-ABI-001-18";
            normType = "shall";
        }
        doc /* The Ring-3 syscall wrapper header shall expose device port I/O, interrupt, and DMA registration stubs. */
    }

    requirement def <'VICTORIOS-ABI-001-19'> SyscallStubsGranLeaf05 {
        @NormativeRef {
            'standard' = "VICTORIOS-SEC";
            volume = "Syscall ABI";
            clause = "VICTORIOS-ABI-001-19";
            normType = "shall";
        }
        doc /* The Ring-3 syscall wrapper header shall expose futex locking, signal, and server-guard helper stubs. */
    }

    requirement def <'VICTORIOS-SRV-NET-001-14'> NetMainGranLeaf01 {
        @NormativeRef {
            'standard' = "IEEE Std 1003.1-2024";
            volume = "XSH";
            clause = "socket";
            normType = "shall";
        }
        doc /* The network server main unit shall process loopback packets and dispatch socket IPC operations safely. */
    }

    requirement def <'VICTORIOS-SRV-NET-001-25'> NetMainNicAdapterLeaf {
        @NormativeRef {
            'standard' = "Intel Ethernet Controller I210 Datasheet";
            volume = "Rev. 3.7";
            clause = "Sec. 4.6 / 7.1 / 7.2";
            normType = "shall";
        }
        doc /* The network server adapter shall dispatch frame and interrupt operations across e1000 and I210 hardware. */
    }

    requirement def <'VICTORIOS-CORE-003-09'> PosixDevFbInputGranLeaf01 {
        @NormativeRef {
            'standard' = "VICTORIOS-SEC";
            volume = "Display";
            clause = "VICTORIOS-CORE-003-09";
            normType = "shall";
        }
        doc /* The POSIX device unit shall manage framebuffer capabilities, input reads, and descriptor close cleanup. */
    }

    requirement def <'VICTORIOS-CORE-002-08'> PosixScmOpsGranLeaf01 {
        @NormativeRef {
            'standard' = "IEEE Std 1003.1-2024";
            volume = "XSH";
            clause = "sendmsg";
            normType = "shall";
        }
        doc /* The POSIX ancillary unit shall validate, queue, and deliver transferred descriptors over Unix sockets. */
    }

    requirement def <'VICTORIOS-CORE-004-06'> PosixMountOpsGranLeaf01 {
        @NormativeRef {
            'standard' = "VICTORIOS-SEC";
            volume = "VFS Mounts";
            clause = "VICTORIOS-CORE-004-06";
            normType = "shall";
        }
        doc /* The POSIX mount unit shall register provider slots, manage shared windows, and handle unmount requests. */
    }

    requirement def <'VICTORIOS-CORE-004-07'> PosixMountOpsGranLeaf02 {
        @NormativeRef {
            'standard' = "VICTORIOS-SEC";
            volume = "VFS Mounts";
            clause = "VICTORIOS-CORE-004-07";
            normType = "shall";
        }
        doc /* The POSIX mount unit shall stage deferred requests, process replies, and wake waiting clients cleanly. */
    }

    requirement def <'VICTORIOS-CORE-004-08'> VfsMountProviderGranLeaf01 {
        @NormativeRef {
            'standard' = "VICTORIOS-SEC";
            volume = "VFS Mounts";
            clause = "VICTORIOS-CORE-004-08";
            normType = "shall";
        }
        doc /* The VFS mount-provider unit shall manage external mount tables, handle pools, and disconnect flags. */
    }

    requirement def <'VICTORIOS-CORE-004-09'> VfsMountProviderGranLeaf02 {
        @NormativeRef {
            'standard' = "VICTORIOS-SEC";
            volume = "VFS Mounts";
            clause = "VICTORIOS-CORE-004-09";
            normType = "shall";
        }
        doc /* The VFS mount-provider unit shall build wire requests and apply completed provider replies cleanly. */
    }

    requirement def <'VICTORIOS-SRV-VFS-001-16'> VfsIpcHandlersGranLeaf01 {
        @NormativeRef {
            'standard' = "VICTORIOS-SEC";
            volume = "VFS";
            clause = "VICTORIOS-SRV-VFS-001-16";
            normType = "shall";
        }
        doc /* The VFS IPC handler unit shall dispatch file metadata, directory, and link requests cleanly. */
    }

    requirement def <'VICTORIOS-SRV-VFS-001-17'> VfsIpcHandlersGranLeaf02 {
        @NormativeRef {
            'standard' = "VICTORIOS-SEC";
            volume = "VFS";
            clause = "VICTORIOS-SRV-VFS-001-17";
            normType = "shall";
        }
        doc /* The VFS IPC handler unit shall forward permission, ownership, timestamp, and console requests safely. */
    }

    requirement def <'VICTORIOS-SRV-VFS-001-18'> VfsMainGranLeaf01 {
        @NormativeRef {
            'standard' = "VICTORIOS-SEC";
            volume = "VFS";
            clause = "VICTORIOS-SRV-VFS-001-18";
            normType = "shall";
        }
        doc /* The VFS server main unit shall adapt block IPC transfers and manage dynamic file buffers. */
    }

    requirement def <'VICTORIOS-SRV-VFS-001-19'> VfsMainGranLeaf02 {
        @NormativeRef {
            'standard' = "VICTORIOS-SEC";
            volume = "VFS";
            clause = "VICTORIOS-SRV-VFS-001-19";
            normType = "shall";
        }
        doc /* The VFS server main unit shall manage open ext2 handle slots and mount boot filesystems. */
    }

    requirement def <'VICTORIOS-SRV-VFS-001-20'> VfsMainGranLeaf03 {
        @NormativeRef {
            'standard' = "VICTORIOS-SEC";
            volume = "VFS";
            clause = "VICTORIOS-SRV-VFS-001-20";
            normType = "shall";
        }
        doc /* The VFS server main unit shall dispatch read-only and read-write operations under server locks. */
    }

    requirement def <'VICTORIOS-SRV-VFS-001-21'> VfsMainGranLeaf04 {
        @NormativeRef {
            'standard' = "VICTORIOS-SEC";
            volume = "VFS";
            clause = "VICTORIOS-SRV-VFS-001-21";
            normType = "shall";
        }
        doc /* The VFS server main unit shall map shared IPC buffers and spawn pinned worker threads. */
    }

    requirement def <'VICTORIOS-SRV-POSIX-001-24'> PosixFdOpsGranLeaf01 {
        @NormativeRef {
            'standard' = "IEEE Std 1003.1-2024";
            volume = "XSH";
            clause = "POSIX.1-2024";
            normType = "shall";
        }
        doc /* The POSIX server PosixFdOps unit shall implement file-descriptor open, read, write, and close operations for group 01. */
    }

    requirement def <'VICTORIOS-SRV-POSIX-001-25'> PosixFdOpsGranLeaf02 {
        @NormativeRef {
            'standard' = "IEEE Std 1003.1-2024";
            volume = "XSH";
            clause = "POSIX.1-2024";
            normType = "shall";
        }
        doc /* The POSIX server PosixFdOps unit shall implement file-descriptor open, read, write, and close operations for group 02. */
    }

    requirement def <'VICTORIOS-SRV-POSIX-001-26'> PosixFdOpsGranLeaf03 {
        @NormativeRef {
            'standard' = "IEEE Std 1003.1-2024";
            volume = "XSH";
            clause = "POSIX.1-2024";
            normType = "shall";
        }
        doc /* The POSIX server PosixFdOps unit shall implement file-descriptor open, read, write, and close operations for group 03. */
    }

    requirement def <'VICTORIOS-SRV-POSIX-001-27'> PosixFsOpsGranLeaf01 {
        @NormativeRef {
            'standard' = "IEEE Std 1003.1-2024";
            volume = "XSH";
            clause = "POSIX.1-2024";
            normType = "shall";
        }
        doc /* The POSIX server PosixFsOps unit shall implement filesystem namespace, directory, and symlink operations for group 01. */
    }

    requirement def <'VICTORIOS-SRV-POSIX-001-28'> PosixFsOpsGranLeaf02 {
        @NormativeRef {
            'standard' = "IEEE Std 1003.1-2024";
            volume = "XSH";
            clause = "POSIX.1-2024";
            normType = "shall";
        }
        doc /* The POSIX server PosixFsOps unit shall implement filesystem namespace, directory, and symlink operations for group 02. */
    }

    requirement def <'VICTORIOS-SRV-POSIX-001-29'> PosixHelpersGranLeaf01 {
        @NormativeRef {
            'standard' = "IEEE Std 1003.1-2024";
            volume = "XSH";
            clause = "POSIX.1-2024";
            normType = "shall";
        }
        doc /* The POSIX server PosixHelpers unit shall implement shared helper, credential, and reference-update operations for group 01. */
    }

    requirement def <'VICTORIOS-SRV-POSIX-001-30'> PosixHelpersGranLeaf02 {
        @NormativeRef {
            'standard' = "IEEE Std 1003.1-2024";
            volume = "XSH";
            clause = "POSIX.1-2024";
            normType = "shall";
        }
        doc /* The POSIX server PosixHelpers unit shall implement shared helper, credential, and reference-update operations for group 02. */
    }

    requirement def <'VICTORIOS-SRV-POSIX-001-31'> PosixHelpersGranLeaf03 {
        @NormativeRef {
            'standard' = "IEEE Std 1003.1-2024";
            volume = "XSH";
            clause = "POSIX.1-2024";
            normType = "shall";
        }
        doc /* The POSIX server PosixHelpers unit shall implement shared helper, credential, and reference-update operations for group 03. */
    }

    requirement def <'VICTORIOS-SRV-POSIX-001-32'> PosixHelpersGranLeaf04 {
        @NormativeRef {
            'standard' = "IEEE Std 1003.1-2024";
            volume = "XSH";
            clause = "POSIX.1-2024";
            normType = "shall";
        }
        doc /* The POSIX server PosixHelpers unit shall implement shared helper, credential, and reference-update operations for group 04. */
    }

    requirement def <'VICTORIOS-SRV-POSIX-001-33'> PosixInternalGranLeaf01 {
        @NormativeRef {
            'standard' = "IEEE Std 1003.1-2024";
            volume = "XSH";
            clause = "POSIX.1-2024";
            normType = "shall";
        }
        doc /* The POSIX server PosixInternal unit shall implement internal server state, table, and prototype operations for group 01. */
    }

    requirement def <'VICTORIOS-SRV-POSIX-001-34'> PosixInternalGranLeaf02 {
        @NormativeRef {
            'standard' = "IEEE Std 1003.1-2024";
            volume = "XSH";
            clause = "POSIX.1-2024";
            normType = "shall";
        }
        doc /* The POSIX server PosixInternal unit shall implement internal server state, table, and prototype operations for group 02. */
    }

    requirement def <'VICTORIOS-SRV-POSIX-001-35'> PosixInternalGranLeaf03 {
        @NormativeRef {
            'standard' = "IEEE Std 1003.1-2024";
            volume = "XSH";
            clause = "POSIX.1-2024";
            normType = "shall";
        }
        doc /* The POSIX server PosixInternal unit shall implement internal server state, table, and prototype operations for group 03. */
    }

    requirement def <'VICTORIOS-SRV-POSIX-001-36'> PosixInternalGranLeaf04 {
        @NormativeRef {
            'standard' = "IEEE Std 1003.1-2024";
            volume = "XSH";
            clause = "POSIX.1-2024";
            normType = "shall";
        }
        doc /* The POSIX server PosixInternal unit shall implement internal server state, table, and prototype operations for group 04. */
    }

    requirement def <'VICTORIOS-SRV-POSIX-001-37'> PosixInternalGranLeaf05 {
        @NormativeRef {
            'standard' = "IEEE Std 1003.1-2024";
            volume = "XSH";
            clause = "POSIX.1-2024";
            normType = "shall";
        }
        doc /* The POSIX server PosixInternal unit shall implement internal server state, table, and prototype operations for group 05. */
    }

    requirement def <'VICTORIOS-SRV-POSIX-001-38'> PosixInternalGranLeaf06 {
        @NormativeRef {
            'standard' = "IEEE Std 1003.1-2024";
            volume = "XSH";
            clause = "POSIX.1-2024";
            normType = "shall";
        }
        doc /* The POSIX server PosixInternal unit shall implement internal server state, table, and prototype operations for group 06. */
    }

    requirement def <'VICTORIOS-SRV-POSIX-001-39'> PosixInternalGranLeaf07 {
        @NormativeRef {
            'standard' = "IEEE Std 1003.1-2024";
            volume = "XSH";
            clause = "POSIX.1-2024";
            normType = "shall";
        }
        doc /* The POSIX server PosixInternal unit shall implement internal server state, table, and prototype operations for group 07. */
    }

    requirement def <'VICTORIOS-SRV-POSIX-001-40'> PosixInternalGranLeaf08 {
        @NormativeRef {
            'standard' = "IEEE Std 1003.1-2024";
            volume = "XSH";
            clause = "POSIX.1-2024";
            normType = "shall";
        }
        doc /* The POSIX server PosixInternal unit shall implement internal server state, table, and prototype operations for group 08. */
    }

    requirement def <'VICTORIOS-SRV-POSIX-001-41'> PosixInternalGranLeaf09 {
        @NormativeRef {
            'standard' = "IEEE Std 1003.1-2024";
            volume = "XSH";
            clause = "POSIX.1-2024";
            normType = "shall";
        }
        doc /* The POSIX server PosixInternal unit shall implement internal server state, table, and prototype operations for group 09. */
    }

    requirement def <'VICTORIOS-SRV-POSIX-001-42'> PosixInternalGranLeaf10 {
        @NormativeRef {
            'standard' = "IEEE Std 1003.1-2024";
            volume = "XSH";
            clause = "POSIX.1-2024";
            normType = "shall";
        }
        doc /* The POSIX server PosixInternal unit shall implement internal server state, table, and prototype operations for group 10. */
    }

    requirement def <'VICTORIOS-SRV-POSIX-001-43'> PosixIpcOpsGranLeaf01 {
        @NormativeRef {
            'standard' = "IEEE Std 1003.1-2024";
            volume = "XSH";
            clause = "POSIX.1-2024";
            normType = "shall";
        }
        doc /* The POSIX server PosixIpcOps unit shall implement System V IPC and message-queue operations for group 01. */
    }

    requirement def <'VICTORIOS-SRV-POSIX-001-44'> PosixIpcOpsGranLeaf02 {
        @NormativeRef {
            'standard' = "IEEE Std 1003.1-2024";
            volume = "XSH";
            clause = "POSIX.1-2024";
            normType = "shall";
        }
        doc /* The POSIX server PosixIpcOps unit shall implement System V IPC and message-queue operations for group 02. */
    }

    requirement def <'VICTORIOS-SRV-POSIX-001-45'> PosixMainGranLeaf01 {
        @NormativeRef {
            'standard' = "IEEE Std 1003.1-2024";
            volume = "XSH";
            clause = "POSIX.1-2024";
            normType = "shall";
        }
        doc /* The POSIX server PosixMain unit shall implement worker dispatch loop and fast-stat operations for group 01. */
    }

    requirement def <'VICTORIOS-SRV-POSIX-001-46'> PosixNetOpsGranLeaf01 {
        @NormativeRef {
            'standard' = "IEEE Std 1003.1-2024";
            volume = "XSH";
            clause = "POSIX.1-2024";
            normType = "shall";
        }
        doc /* The POSIX server PosixNetOps unit shall implement socket creation, binding, and transport operations for group 01. */
    }

    requirement def <'VICTORIOS-SRV-POSIX-001-47'> PosixPathStatOpsGranLeaf01 {
        @NormativeRef {
            'standard' = "IEEE Std 1003.1-2024";
            volume = "XSH";
            clause = "POSIX.1-2024";
            normType = "shall";
        }
        doc /* The POSIX server PosixPathStatOps unit shall implement pathname metadata, truncate, and chroot operations for group 01. */
    }

    requirement def <'VICTORIOS-SRV-POSIX-001-48'> PosixPipePtyOpsGranLeaf01 {
        @NormativeRef {
            'standard' = "IEEE Std 1003.1-2024";
            volume = "XSH";
            clause = "POSIX.1-2024";
            normType = "shall";
        }
        doc /* The POSIX server PosixPipePtyOps unit shall implement pipe, poll, and pseudo-terminal operations for group 01. */
    }

    requirement def <'VICTORIOS-SRV-POSIX-001-49'> PosixPollLockOpsGranLeaf01 {
        @NormativeRef {
            'standard' = "IEEE Std 1003.1-2024";
            volume = "XSH";
            clause = "POSIX.1-2024";
            normType = "shall";
        }
        doc /* The POSIX server PosixPollLockOps unit shall implement descriptor polling, fstat, and record-lock operations for group 01. */
    }

    requirement def <'VICTORIOS-SRV-POSIX-001-50'> PosixPollLockOpsGranLeaf02 {
        @NormativeRef {
            'standard' = "IEEE Std 1003.1-2024";
            volume = "XSH";
            clause = "POSIX.1-2024";
            normType = "shall";
        }
        doc /* The POSIX server PosixPollLockOps unit shall implement descriptor polling, fstat, and record-lock operations for group 02. */
    }

    requirement def <'VICTORIOS-SRV-POSIX-001-51'> PosixProcFsOpsGranLeaf01 {
        @NormativeRef {
            'standard' = "IEEE Std 1003.1-2024";
            volume = "XSH";
            clause = "POSIX.1-2024";
            normType = "shall";
        }
        doc /* The POSIX server PosixProcFsOps unit shall implement virtual procfs lookup and formatting operations for group 01. */
    }

    requirement def <'VICTORIOS-SRV-POSIX-001-52'> PosixProcFsOpsGranLeaf02 {
        @NormativeRef {
            'standard' = "IEEE Std 1003.1-2024";
            volume = "XSH";
            clause = "POSIX.1-2024";
            normType = "shall";
        }
        doc /* The POSIX server PosixProcFsOps unit shall implement virtual procfs lookup and formatting operations for group 02. */
    }

    requirement def <'VICTORIOS-SRV-POSIX-001-53'> PosixProcOpsGranLeaf01 {
        @NormativeRef {
            'standard' = "IEEE Std 1003.1-2024";
            volume = "XSH";
            clause = "POSIX.1-2024";
            normType = "shall";
        }
        doc /* The POSIX server PosixProcOps unit shall implement process creation, exec, and identity operations for group 01. */
    }

    requirement def <'VICTORIOS-SRV-POSIX-001-54'> PosixProcOpsGranLeaf02 {
        @NormativeRef {
            'standard' = "IEEE Std 1003.1-2024";
            volume = "XSH";
            clause = "POSIX.1-2024";
            normType = "shall";
        }
        doc /* The POSIX server PosixProcOps unit shall implement process creation, exec, and identity operations for group 02. */
    }

    requirement def <'VICTORIOS-SRV-POSIX-001-55'> PosixProcOpsGranLeaf03 {
        @NormativeRef {
            'standard' = "IEEE Std 1003.1-2024";
            volume = "XSH";
            clause = "POSIX.1-2024";
            normType = "shall";
        }
        doc /* The POSIX server PosixProcOps unit shall implement process creation, exec, and identity operations for group 03. */
    }

    requirement def <'VICTORIOS-SRV-POSIX-001-56'> PosixWaitSignalOpsGranLeaf01 {
        @NormativeRef {
            'standard' = "IEEE Std 1003.1-2024";
            volume = "XSH";
            clause = "POSIX.1-2024";
            normType = "shall";
        }
        doc /* The POSIX server PosixWaitSignalOps unit shall implement wait status and signal dispatch operations for group 01. */
    }

    requirement def <'VICTORIOS-CORE-004-11'> PosixMountOpsCore004Leaf11 {
        @NormativeRef {
            'standard' = "VICTORIOS-SEC";
            volume = "Ring-3 Servers";
            clause = "VICTORIOS-CORE-004-11";
            normType = "shall";
        }
        doc /* The PosixMountOps module shall provide verified helper routines for group 11. */
    }

    requirement def <'VICTORIOS-SRV-POSIX-001-58'> PosixHelpersSrvPosix001Leaf58 {
        @NormativeRef {
            'standard' = "VICTORIOS-SEC";
            volume = "Ring-3 Servers";
            clause = "VICTORIOS-SRV-POSIX-001-58";
            normType = "shall";
        }
        doc /* The PosixHelpers module shall provide verified helper routines for group 58. */
    }

    requirement def <'VICTORIOS-SRV-POSIX-001-59'> PosixPollLockOpsSrvPosix001Leaf59 {
        @NormativeRef {
            'standard' = "VICTORIOS-SEC";
            volume = "Ring-3 Servers";
            clause = "VICTORIOS-SRV-POSIX-001-59";
            normType = "shall";
        }
        doc /* The PosixPollLockOps module shall provide verified helper routines for group 59. */
    }

    requirement def <'VICTORIOS-SRV-POSIX-001-60'> PosixPathStatOpsSrvPosix001Leaf60 {
        @NormativeRef {
            'standard' = "VICTORIOS-SEC";
            volume = "Ring-3 Servers";
            clause = "VICTORIOS-SRV-POSIX-001-60";
            normType = "shall";
        }
        doc /* The PosixPathStatOps module shall provide verified helper routines for group 60. */
    }

    requirement def <'VICTORIOS-SRV-POSIX-001-61'> PosixWaitSignalOpsSrvPosix001Leaf61 {
        @NormativeRef {
            'standard' = "VICTORIOS-SEC";
            volume = "Ring-3 Servers";
            clause = "VICTORIOS-SRV-POSIX-001-61";
            normType = "shall";
        }
        doc /* The PosixWaitSignalOps module shall provide verified helper routines for group 61. */
    }

    requirement def <'VICTORIOS-SRV-POSIX-001-62'> PosixHelpersSrvPosix001Leaf62 {
        @NormativeRef {
            'standard' = "VICTORIOS-SEC";
            volume = "Ring-3 Servers";
            clause = "VICTORIOS-SRV-POSIX-001-62";
            normType = "shall";
        }
        doc /* The PosixHelpers module shall provide verified helper routines for group 62. */
    }

    requirement def <'VICTORIOS-SRV-POSIX-001-63'> PosixHelpersSrvPosix001Leaf63 {
        @NormativeRef {
            'standard' = "VICTORIOS-SEC";
            volume = "Ring-3 Servers";
            clause = "VICTORIOS-SRV-POSIX-001-63";
            normType = "shall";
        }
        doc /* The PosixHelpers module shall provide verified helper routines for group 63. */
    }

    requirement def <'VICTORIOS-SRV-POSIX-001-64'> PosixHelpersSrvPosix001Leaf64 {
        @NormativeRef {
            'standard' = "VICTORIOS-SEC";
            volume = "Ring-3 Servers";
            clause = "VICTORIOS-SRV-POSIX-001-64";
            normType = "shall";
        }
        doc /* The PosixHelpers module shall provide verified helper routines for group 64. */
    }

    requirement def <'VICTORIOS-SRV-POSIX-001-65'> PosixHelpersSrvPosix001Leaf65 {
        @NormativeRef {
            'standard' = "VICTORIOS-SEC";
            volume = "Ring-3 Servers";
            clause = "VICTORIOS-SRV-POSIX-001-65";
            normType = "shall";
        }
        doc /* The PosixHelpers module shall provide verified helper routines for group 65. */
    }

    requirement def <'VICTORIOS-SRV-POSIX-001-66'> PosixNetOpsSrvPosix001Leaf66 {
        @NormativeRef {
            'standard' = "VICTORIOS-SEC";
            volume = "Ring-3 Servers";
            clause = "VICTORIOS-SRV-POSIX-001-66";
            normType = "shall";
        }
        doc /* The PosixNetOps module shall provide verified helper routines for group 66. */
    }

    requirement def <'VICTORIOS-SRV-POSIX-001-67'> PosixPathStatOpsSrvPosix001Leaf67 {
        @NormativeRef {
            'standard' = "VICTORIOS-SEC";
            volume = "Ring-3 Servers";
            clause = "VICTORIOS-SRV-POSIX-001-67";
            normType = "shall";
        }
        doc /* The PosixPathStatOps module shall provide verified helper routines for group 67. */
    }

    requirement def <'VICTORIOS-SRV-POSIX-001-68'> PosixPollLockOpsSrvPosix001Leaf68 {
        @NormativeRef {
            'standard' = "VICTORIOS-SEC";
            volume = "Ring-3 Servers";
            clause = "VICTORIOS-SRV-POSIX-001-68";
            normType = "shall";
        }
        doc /* The PosixPollLockOps module shall provide verified helper routines for group 68. */
    }

    requirement def <'VICTORIOS-SRV-POSIX-001-69'> PosixPollLockOpsSrvPosix001Leaf69 {
        @NormativeRef {
            'standard' = "VICTORIOS-SEC";
            volume = "Ring-3 Servers";
            clause = "VICTORIOS-SRV-POSIX-001-69";
            normType = "shall";
        }
        doc /* The PosixPollLockOps module shall provide verified helper routines for group 69. */
    }

    requirement def <'VICTORIOS-SRV-POSIX-001-70'> PosixWaitSignalOpsSrvPosix001Leaf70 {
        @NormativeRef {
            'standard' = "VICTORIOS-SEC";
            volume = "Ring-3 Servers";
            clause = "VICTORIOS-SRV-POSIX-001-70";
            normType = "shall";
        }
        doc /* The PosixWaitSignalOps module shall provide verified helper routines for group 70. */
    }

    requirement def <'VICTORIOS-SRV-POSIX-001-71'> PosixWaitSignalOpsSrvPosix001Leaf71 {
        @NormativeRef {
            'standard' = "VICTORIOS-SEC";
            volume = "Ring-3 Servers";
            clause = "VICTORIOS-SRV-POSIX-001-71";
            normType = "shall";
        }
        doc /* The PosixWaitSignalOps module shall provide verified helper routines for group 71. */
    }

    requirement def <'VICTORIOS-SRV-VFS-001-23'> VfsIpcHandlersSrvVfs001Leaf23 {
        @NormativeRef {
            'standard' = "VICTORIOS-SEC";
            volume = "Ring-3 Servers";
            clause = "VICTORIOS-SRV-VFS-001-23";
            normType = "shall";
        }
        doc /* The VfsIpcHandlers module shall provide verified helper routines for group 23. */
    }

    requirement def <'VICTORIOS-SRV-VFS-001-24'> VfsMainSrvVfs001Leaf24 {
        @NormativeRef {
            'standard' = "VICTORIOS-SEC";
            volume = "Ring-3 Servers";
            clause = "VICTORIOS-SRV-VFS-001-24";
            normType = "shall";
        }
        doc /* The VfsMain module shall provide verified helper routines for group 24. */
    }

    requirement def <'VICTORIOS-VTY-004-04'> VfsIpcHandlersVty004Leaf04 {
        @NormativeRef {
            'standard' = "VICTORIOS-SEC";
            volume = "Ring-3 Servers";
            clause = "VICTORIOS-VTY-004-04";
            normType = "shall";
        }
        doc /* The VfsIpcHandlers module shall provide verified helper routines for group 04. */
    }
    requirement def <'VICTORIOS-CORE-003-12'> DriverFbInputCore003Leaf12 {
        @NormativeRef {
            'standard' = "VICTORIOS-SEC";
            volume = "Ring-3 Servers";
            clause = "VICTORIOS-CORE-003-12";
            normType = "shall";
        }
        doc /* The DriverFbInput module shall provide verified helper routines for group 12. */
    }

    requirement def <'VICTORIOS-SRV-DRV-001-07'> DriverMainSrvDrv001Leaf07 {
        @NormativeRef {
            'standard' = "VICTORIOS-SEC";
            volume = "Ring-3 Servers";
            clause = "VICTORIOS-SRV-DRV-001-07";
            normType = "shall";
        }
        doc /* The DriverMain module shall provide verified helper routines for group 07. */
    }

    requirement def <'VICTORIOS-SRV-DRV-001-08'> DriverPlatformLayoutLeaf08 {
        @NormativeRef {
            'standard' = "VICTORIOS-SEC";
            volume = "Ring-3 Servers";
            clause = "VICTORIOS-SRV-DRV-001-08";
            normType = "shall";
        }
        doc /* The DriverInternal header shall declare platform capability slots, virtual mappings, and the I801 port I/O adapter. */
    }

    requirement def <'VICTORIOS-SRV-DRV-001-09'> DriverPlatformDevicesLeaf09 {
        @NormativeRef {
            'standard' = "VICTORIOS-SEC";
            volume = "Ring-3 Servers";
            clause = "VICTORIOS-SRV-DRV-001-09";
            normType = "shall";
        }
        doc /* The DriverPlatformDevices module shall initialise SMBus, xHCI, EHCI, and HDA hardware drivers inside Ring-3 drv.elf. */
    }

    requirement def <'VICTORIOS-SRV-DRV-001-10'> PlatformDeviceInfoLeaf10 {
        @NormativeRef {
            'standard' = "VICTORIOS-SEC";
            volume = "Ring-3 Servers";
            clause = "VICTORIOS-SRV-DRV-001-10";
            normType = "shall";
        }
        doc /* The ServiceProtocol header shall define a fixed-size read-only metadata record for platform devices. */
    }

    requirement def <'VICTORIOS-SRV-DRV-001-11'> DriverGk107glPlatformLeaf11 {
        @NormativeRef {
            'standard' = "NVIDIA Open GPU Documentation";
            volume = "GK107 / NVE7";
            clause = "RAMIN and PFIFO Channel Setup";
            normType = "shall";
        }
        doc /* The DriverPlatformDevices module shall initialise GK107GL GPUs and configure PFIFO channels inside Ring-3 drv.elf. */
    }

    requirement def <'VICTORIOS-SRV-DRV-001-12'> DriverPlatformTimingLeaf12 {
        @NormativeRef {
            'standard' = "VICTORIOS-SEC";
            volume = "Ring-3 Servers";
            clause = "VICTORIOS-SRV-DRV-001-12";
            normType = "shall";
        }
        doc /* The DriverPlatformDevices module shall enforce bounded Ring-3 timer tick waits for EHCI and HDA hardware resets. */
    }

    requirement def <'VICTORIOS-SRV-DRV-001-13'> DriverEllesmerePlatformLeaf13 {
        @NormativeRef {
            'standard' = "AMD Polaris / Ellesmere Register Reference";
            volume = "GFX8 / Polaris 10";
            clause = "MEC HQD and Doorbell Setup";
            normType = "shall";
        }
        doc /* The DriverPlatformDevices module shall initialise AMD Ellesmere GPUs and configure MEC queues inside Ring-3 drv.elf. */
    }

    requirement def <'VICTORIOS-SRV-POSIX-001-72'> PosixHelpersSrvPosix001Leaf72 {
        @NormativeRef {
            'standard' = "VICTORIOS-SEC";
            volume = "Ring-3 Servers";
            clause = "VICTORIOS-SRV-POSIX-001-72";
            normType = "shall";
        }
        doc /* The PosixHelpers module shall provide verified helper routines for group 72. */
    }

    requirement def <'VICTORIOS-SRV-POSIX-001-73'> PosixHelpersSrvPosix001Leaf73 {
        @NormativeRef {
            'standard' = "VICTORIOS-SEC";
            volume = "Ring-3 Servers";
            clause = "VICTORIOS-SRV-POSIX-001-73";
            normType = "shall";
        }
        doc /* The PosixHelpers module shall provide verified helper routines for group 73. */
    }

    requirement def <'VICTORIOS-SRV-POSIX-001-74'> PosixHelpersSrvPosix001Leaf74 {
        @NormativeRef {
            'standard' = "VICTORIOS-SEC";
            volume = "Ring-3 Servers";
            clause = "VICTORIOS-SRV-POSIX-001-74";
            normType = "shall";
        }
        doc /* The PosixHelpers module shall provide verified helper routines for group 74. */
    }

    requirement def <'VICTORIOS-SRV-POSIX-001-75'> PosixWaitSignalOpsSrvPosix001Leaf75 {
        @NormativeRef {
            'standard' = "VICTORIOS-SEC";
            volume = "Ring-3 Servers";
            clause = "VICTORIOS-SRV-POSIX-001-75";
            normType = "shall";
        }
        doc /* The PosixWaitSignalOps module shall provide verified helper routines for group 75. */
    }

    requirement def <'VICTORIOS-SRV-VFS-001-25'> VfsIpcHandlersSrvVfs001Leaf25 {
        @NormativeRef {
            'standard' = "VICTORIOS-SEC";
            volume = "Ring-3 Servers";
            clause = "VICTORIOS-SRV-VFS-001-25";
            normType = "shall";
        }
        doc /* The VfsIpcHandlers module shall provide verified helper routines for group 25. */
    }

    requirement def <'VICTORIOS-SRV-VFS-001-26'> VfsMainSrvVfs001Leaf26 {
        @NormativeRef {
            'standard' = "VICTORIOS-SEC";
            volume = "Ring-3 Servers";
            clause = "VICTORIOS-SRV-VFS-001-26";
            normType = "shall";
        }
        doc /* The VfsMain module shall provide verified helper routines for group 26. */
    }

    requirement def <'VICTORIOS-SRV-DRV-001-14'> PlatformProtocolCapSlotsLeaf14 {
        @NormativeRef {
            'standard' = "VICTORIOS-SEC";
            volume = "Ring-3 Servers";
            clause = "VICTORIOS-SRV-DRV-001-14";
            normType = "shall";
        }
        doc /* The PlatformProtocol header shall declare fixed capability slots for platform devices and interrupts. */
    }

    requirement def <'VICTORIOS-SRV-DRV-001-15'> PlatformProtocolWireTypesLeaf15 {
        @NormativeRef {
            'standard' = "VICTORIOS-SEC";
            volume = "Ring-3 Servers";
            clause = "VICTORIOS-SRV-DRV-001-15";
            normType = "shall";
        }
        doc /* The PlatformProtocol header shall define fixed-size wire records for RAS, audio, and GPU IPC requests. */
    }

    requirement def <'VICTORIOS-SRV-DRV-001-16'> DriverPlatformRuntimeStateLeaf16 {
        @NormativeRef {
            'standard' = "VICTORIOS-SEC";
            volume = "Ring-3 Servers";
            clause = "VICTORIOS-SRV-DRV-001-16";
            normType = "shall";
        }
        doc /* The DriverPlatformRuntime header shall store persistent platform driver instances and USB HID trackers. */
    }

    requirement def <'VICTORIOS-SRV-DRV-001-17'> DriverPlatformRuntimeOpsLeaf17 {
        @NormativeRef {
            'standard' = "VICTORIOS-SEC";
            volume = "Ring-3 Servers";
            clause = "VICTORIOS-SRV-DRV-001-17";
            normType = "shall";
        }
        doc /* The DriverPlatformRuntime unit shall poll USB HID devices and re-initialise drivers after standby promotion. */
    }

    requirement def <'VICTORIOS-SRV-DRV-001-18'> DriverRasIpcHandlerLeaf18 {
        @NormativeRef {
            'standard' = "VICTORIOS-SEC";
            volume = "Ring-3 Servers";
            clause = "VICTORIOS-SRV-DRV-001-18";
            normType = "shall";
        }
        doc /* The DriverRasUsbAudioGpu unit shall collect Xeon RAS snapshots and forward hardware ECC reports to EDAC. */
    }

    requirement def <'VICTORIOS-SRV-DRV-001-19'> DriverAudioIpcHandlerLeaf19 {
        @NormativeRef {
            'standard' = "High Definition Audio Specification";
            volume = "Rev. 1.0a";
            clause = "Sec. 4.5";
            normType = "shall";
        }
        doc /* The DriverRasUsbAudioGpu unit shall serve persistent HDA PCM stream submission and status queries. */
    }

    requirement def <'VICTORIOS-SRV-DRV-001-20'> DriverGpuIpcHandlerLeaf20 {
        @NormativeRef {
            'standard' = "AMD Polaris / Ellesmere Register Reference";
            volume = "GFX8 / GK107";
            clause = "Compute Queue Dispatch";
            normType = "shall";
        }
        doc /* The DriverRasUsbAudioGpu unit shall serve persistent OpenCL bridge and display requests for wired GPUs. */
    }

    requirement def <'VICTORIOS-SRV-VFS-001-27'> VfsPlatformForwardLeaf27 {
        @NormativeRef {
            'standard' = "VICTORIOS-SEC";
            volume = "Ring-3 Servers";
            clause = "VICTORIOS-SRV-VFS-001-27";
            normType = "shall";
        }
        doc /* The VfsDevFbInput unit shall forward RAS, audio, and GPU requests to drv.elf with failover retry. */
    }

    requirement def <'VICTORIOS-SRV-POSIX-001-76'> PosixRasProcFsLeaf76 {
        @NormativeRef {
            'standard' = "VICTORIOS-SEC";
            volume = "Ring-3 Servers";
            clause = "VICTORIOS-SRV-POSIX-001-76";
            normType = "shall";
        }
        doc /* The ProcFs and PosixProcFsOps units shall expose platform RAS telemetry at /proc/ras. */
    }

    requirement def <'VICTORIOS-SRV-POSIX-001-77'> PosixAudioDeviceLeaf77 {
        @NormativeRef {
            'standard' = "VICTORIOS-SEC";
            volume = "Ring-3 Servers";
            clause = "VICTORIOS-SRV-POSIX-001-77";
            normType = "shall";
        }
        doc /* The PosixDevFbInput unit shall expose persistent /dev/audio0 PCM stream operations. */
    }

    requirement def <'VICTORIOS-SRV-POSIX-001-78'> PosixGpuDeviceLeaf78 {
        @NormativeRef {
            'standard' = "VICTORIOS-SEC";
            volume = "Ring-3 Servers";
            clause = "VICTORIOS-SRV-POSIX-001-78";
            normType = "shall";
        }
        doc /* The PosixDevFbInput unit shall expose /dev/gpu0 through /dev/gpu3 and /dev/ellesmere0 devices. */
    }

    requirement def <'VICTORIOS-SRV-NET-001-26'> NetMultiNicStatusLeaf26 {
        @NormativeRef {
            'standard' = "Intel I210 Ethernet Controller Datasheet";
            volume = "Rev. 3.7";
            clause = "PCIe Function Status";
            normType = "shall";
        }
        doc /* The NetMain server shall report discovered I210 port count and active port index via NicStatus. */
    }

    requirement def <'VICTORIOS-SRV-DRV-001-21'> PlatformProtocolIrqSlotsLeaf21 {
        @NormativeRef {
            'standard' = "VICTORIOS-SEC";
            volume = "Ring-3 Servers";
            clause = "VICTORIOS-SRV-DRV-001-21";
            normType = "shall";
        }
        doc /* The PlatformProtocol header shall declare ECAM, secondary EHCI, and hardware interrupt capability slots. */
    }

    requirement def <'VICTORIOS-SRV-DRV-001-22'> DriverPlatformRuntimeAddrsLeaf22 {
        @NormativeRef {
            'standard' = "VICTORIOS-SEC";
            volume = "Ring-3 Servers";
            clause = "VICTORIOS-SRV-DRV-001-22";
            normType = "shall";
        }
        doc /* The DriverPlatformRuntime header shall define fixed virtual addresses for platform MMIO and ECAM mappings. */
    }

    requirement def <'VICTORIOS-SRV-DRV-001-23'> DriverPlatformRasBindLeaf23 {
        @NormativeRef {
            'standard' = "VICTORIOS-SEC";
            volume = "Ring-3 Servers";
            clause = "VICTORIOS-SRV-DRV-001-23";
            normType = "shall";
        }
        doc /* The DriverPlatformRuntime unit shall map ECAM windows and bind Xeon RAS drivers in drv.elf. */
    }

    requirement def <'VICTORIOS-SRV-DRV-001-24'> DriverEhciBootHidRuntimeLeaf24 {
        @NormativeRef {
            'standard' = "Enhanced Host Controller Interface Specification for USB";
            volume = "Rev. 1.0";
            clause = "Sec. 4.8";
            normType = "shall";
        }
        doc /* The DriverPlatformDevices unit shall run two-stage control transfers and arm EHCI Boot-HID periodic endpoints. */
    }

    requirement def <'VICTORIOS-SRV-DRV-001-25'> DriverEhciBootHidPollLeaf25 {
        @NormativeRef {
            'standard' = "Enhanced Host Controller Interface Specification for USB";
            volume = "Rev. 1.0";
            clause = "Sec. 4.8";
            normType = "shall";
        }
        doc /* The DriverPlatformRuntime unit shall poll completed EHCI Boot-HID reports and re-arm periodic transfers. */
    }

    requirement def <'VICTORIOS-SRV-DRV-001-26'> PlatformProtocolEllesmereVramLeaf26 {
        @NormativeRef {
            'standard' = "AMD Polaris / Ellesmere Register Reference";
            volume = "GFX8 / Polaris 10";
            clause = "BAR0 VRAM Display Aperture";
            normType = "shall";
        }
        doc /* The PlatformProtocol header shall declare the Ellesmere VRAM capability slot for display scanout. */
    }

    requirement def <'VICTORIOS-SRV-DRV-001-27'> DriverEllesmereDisplayLeaf27 {
        @NormativeRef {
            'standard' = "AMD Polaris / Ellesmere Register Reference";
            volume = "Polaris / DCE 11.2";
            clause = "Primary Surface Scanout";
            normType = "shall";
        }
        doc /* The DriverRasUsbAudioGpu unit shall probe active Ellesmere pipes and bind fallback display surfaces. */
    }

    requirement def <'VICTORIOS-SRV-DRV-001-28'> DriverBootConsoleMirrorLeaf28 {
        @NormativeRef {
            'standard' = "VICTORIOS-SEC";
            volume = "Ring-3 Servers";
            clause = "VICTORIOS-SRV-DRV-001-28";
            normType = "shall";
        }
        doc /* The DriverPlatformRuntime unit shall mirror driver boot diagnostics to the active framebuffer terminal. */
    }

    requirement def <'VICTORIOS-SRV-DRV-001-29'> DriverXhciBootHidLeaf29 {
        @NormativeRef {
            'standard' = "eXtensible Host Controller Interface Specification";
            volume = "Rev. 1.2";
            clause = "Sec. 4.3";
            normType = "shall";
        }
        doc /* The DriverXhciHid unit shall enumerate connected xHCI root ports and execute control transfers for Boot-HID devices. */
    }

    requirement def <'VICTORIOS-SRV-DRV-001-30'> DriverXhciBootHidPollLeaf30 {
        @NormativeRef {
            'standard' = "eXtensible Host Controller Interface Specification";
            volume = "Rev. 1.2";
            clause = "Sec. 4.11";
            normType = "shall";
        }
        doc /* The DriverXhciHid unit shall configure Interrupt-IN keyboard endpoints, poll Boot reports, and forward Cmd diagnostics triggers. */
    }

    requirement def <'VICTORIOS-SRV-DRV-001-31'> DriverXhciPortProbeLeaf31 {
        @NormativeRef {
            'standard' = "eXtensible Host Controller Interface Specification";
            volume = "Rev. 1.2";
            clause = "Sec. 4.3";
            normType = "shall";
        }
        doc /* The DriverXhciHid unit shall address xHCI ports, adjust endpoint packet sizes, and decode Boot-HID keyboard events. */
    }

    requirement def <'VICTORIOS-SRV-DRV-001-32'> DriverXhciBootConfigLeaf32 {
        @NormativeRef {
            'standard' = "eXtensible Host Controller Interface Specification";
            volume = "Rev. 1.2";
            clause = "Sec. 4.6";
            normType = "shall";
        }
        doc /* The DriverXhciHid unit shall parse USB configuration descriptors, bind Boot-HID keyboard interfaces, and release failed device slots. */
    }

    requirement def <'VICTORIOS-SRV-POSIX-001-79'> PosixGpuOpenDescTableLeaf79 {
        @NormativeRef {
            'standard' = "VICTORIOS-SEC";
            volume = "Ring-3 Servers";
            clause = "VICTORIOS-SRV-POSIX-001-79";
            normType = "shall";
        }
        doc /* The PosixDevFbInput unit shall isolate PlatformGpuReply state per open GPU file description with reference counting. */
    }
}
