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
        doc /* The block server shall enforce disk block bounds, multi-client buffer isolation, port routing, and cache flushes. */
    }

    requirement def <'VICTORIOS-SRV-DRV-001'> DrvServerHardwareIsolation {
        @NormativeRef {
            'standard' = "VICTORIOS-SEC";
            volume = "Userspace";
            clause = "VICTORIOS-SRV-DRV-001";
            normType = "shall";
        }
        doc /* The driver server shall restrict port input-output, framebuffer terminal, keyboard, clock, and ramdisk access. */
    }

    requirement def <'VICTORIOS-SRV-VFS-001-01'> VfsPathnameAndDacSafetyLeaf01 {
        @NormativeRef {
            'standard' = "IEEE Std 1003.1-2024";
            volume = "XBD";
            clause = "Sec. 4.16";
            normType = "shall";
        }
        doc /* The VFS server shall authenticate IPC callers and dispatch bounded filesystem operations in Ring 3. */
    }

    requirement def <'VICTORIOS-SRV-VFS-001-02'> VfsPathnameAndDacSafetyLeaf02 {
        @NormativeRef {
            'standard' = "IEEE Std 1003.1-2024";
            volume = "XBD";
            clause = "Sec. 4.16";
            normType = "shall";
        }
        doc /* The ext2 driver shall validate superblocks, enforce block bounds, and flush dirty write-back cache sectors. */
    }

    requirement def <'VICTORIOS-SRV-VFS-001-03'> VfsPathnameAndDacSafetyLeaf03 {
        @NormativeRef {
            'standard' = "IEEE Std 1003.1-2024";
            volume = "XBD";
            clause = "Sec. 4.16";
            normType = "shall";
        }
        doc /* The pipe implementation shall enforce bounded circular buffers, reader-writer counts, and broken-pipe semantics. */
    }

    requirement def <'VICTORIOS-SRV-VFS-001-04'> VfsPathnameAndDacSafetyLeaf04 {
        @NormativeRef {
            'standard' = "IEEE Std 1003.1-2024";
            volume = "XBD";
            clause = "Sec. 4.16";
            normType = "shall";
        }
        doc /* The TAR archive parser shall validate USTAR headers, octal sizes, and bounds before exposing entries. */
    }

    requirement def <'VICTORIOS-SRV-VFS-001-05'> VfsPathnameAndDacSafetyLeaf05 {
        @NormativeRef {
            'standard' = "IEEE Std 1003.1-2024";
            volume = "XBD";
            clause = "Sec. 4.16";
            normType = "shall";
        }
        doc /* The VFS core shall normalise paths, resolve bounded symbolic links, and enforce discretionary access control. */
    }

    requirement def <'VICTORIOS-SRV-VFS-001-06'> VfsPathnameAndDacSafetyLeaf06 {
        @NormativeRef {
            'standard' = "IEEE Std 1003.1-2024";
            volume = "XBD";
            clause = "Sec. 4.16";
            normType = "shall";
        }
        doc /* The file lock table shall track advisory byte-range locks and detect conflicting read-write owners. */
    }

    requirement def <'VICTORIOS-SRV-VFS-001-07'> VfsPathnameAndDacSafetyLeaf07 {
        @NormativeRef {
            'standard' = "IEEE Std 1003.1-2024";
            volume = "XBD";
            clause = "Sec. 4.16";
            normType = "shall";
        }
        doc /* The procfs generator shall confine per-process status inspection to root or matching process identifiers. */
    }

    requirement def <'VICTORIOS-SRV-POSIX-001-01'> PosixServerStateMachinesLeaf01 {
        @NormativeRef {
            'standard' = "IEEE Std 1003.1-2024";
            volume = "XSH";
            clause = "Sec. 2.4";
            normType = "shall";
        }
        doc /* The POSIX server shall authenticate client badges and dispatch isolated process and descriptor operations. */
    }

    requirement def <'VICTORIOS-SRV-POSIX-001-02'> PosixServerStateMachinesLeaf02 {
        @NormativeRef {
            'standard' = "IEEE Std 1003.1-2024";
            volume = "XSH";
            clause = "Sec. 2.4";
            normType = "shall";
        }
        doc /* The credentials module shall enforce setuid transitions, supplementary group checks, and sticky-bit ownership rules. */
    }

    requirement def <'VICTORIOS-SRV-POSIX-001-03'> PosixServerStateMachinesLeaf03 {
        @NormativeRef {
            'standard' = "IEEE Std 1003.1-2024";
            volume = "XSH";
            clause = "Sec. 2.4";
            normType = "shall";
        }
        doc /* The loopback socket table shall isolate local stream and datagram queues within bounded buffer limits. */
    }

    requirement def <'VICTORIOS-SRV-POSIX-001-04'> PosixServerStateMachinesLeaf04 {
        @NormativeRef {
            'standard' = "IEEE Std 1003.1-2024";
            volume = "XSH";
            clause = "Sec. 2.4";
            normType = "shall";
        }
        doc /* The message queue table shall enforce POSIX message priorities, capacity bounds, and access permissions. */
    }

    requirement def <'VICTORIOS-SRV-POSIX-001-05'> PosixServerStateMachinesLeaf05 {
        @NormativeRef {
            'standard' = "IEEE Std 1003.1-2024";
            volume = "XSH";
            clause = "Sec. 2.4";
            normType = "shall";
        }
        doc /* The process table shall track process groups, sessions, parent-child links, and inherited credentials safely. */
    }

    requirement def <'VICTORIOS-SRV-POSIX-001-06'> PosixServerStateMachinesLeaf06 {
        @NormativeRef {
            'standard' = "IEEE Std 1003.1-2024";
            volume = "XSH";
            clause = "Sec. 2.4";
            normType = "shall";
        }
        doc /* The pseudoterminal module shall enforce canonical line editing, job-control signals, and bounded ring buffers. */
    }

    requirement def <'VICTORIOS-SRV-POSIX-001-07'> PosixServerStateMachinesLeaf07 {
        @NormativeRef {
            'standard' = "IEEE Std 1003.1-2024";
            volume = "XSH";
            clause = "Sec. 2.4";
            normType = "shall";
        }
        doc /* The signal state table shall queue pending signals, enforce uncatchable masks, and compute signal frames. */
    }

    requirement def <'VICTORIOS-SRV-POSIX-001-08'> PosixServerStateMachinesLeaf08 {
        @NormativeRef {
            'standard' = "IEEE Std 1003.1-2024";
            volume = "XSH";
            clause = "Sec. 2.4";
            normType = "shall";
        }
        doc /* The System V IPC table shall isolate shared memory, semaphores, and message queues within fixed limits. */
    }

    requirement def <'VICTORIOS-SRV-NET-001-01'> NetServerProtocolSafetyLeaf01 {
        @NormativeRef {
            'standard' = "IEEE Std 1003.1-2024";
            volume = "XSH";
            clause = "Sec. 2.10";
            normType = "shall";
        }
        doc /* The network server shall validate socket capabilities and isolate packet processing in Ring 3. */
    }

    requirement def <'VICTORIOS-SRV-NET-001-02'> NetServerProtocolSafetyLeaf02 {
        @NormativeRef {
            'standard' = "IEEE Std 1003.1-2024";
            volume = "XSH";
            clause = "Sec. 2.10";
            normType = "shall";
        }
        doc /* The e1000 driver shall bound descriptor rings, packet lengths, and DMA buffer offsets safely. */
    }

    requirement def <'VICTORIOS-SRV-NET-001-03'> NetServerProtocolSafetyLeaf03 {
        @NormativeRef {
            'standard' = "IEEE Std 1003.1-2024";
            volume = "XSH";
            clause = "Sec. 2.10";
            normType = "shall";
        }
        doc /* The PCI enumerator shall validate configuration-space offsets, BAR masks, and bus-device-function bounds. */
    }

    requirement def <'VICTORIOS-SRV-NET-001-04'> NetServerProtocolSafetyLeaf04 {
        @NormativeRef {
            'standard' = "IEEE Std 1003.1-2024";
            volume = "XSH";
            clause = "Sec. 2.10";
            normType = "shall";
        }
        doc /* The network protocol codec shall validate Ethernet, ARP, IPv4, ICMP, UDP, and TCP packet headers. */
    }

    requirement def <'VICTORIOS-SRV-NET-001-05'> NetServerProtocolSafetyLeaf05 {
        @NormativeRef {
            'standard' = "IEEE Std 1003.1-2024";
            volume = "XSH";
            clause = "Sec. 2.10";
            normType = "shall";
        }
        doc /* The network stack shall manage TCP states, routing tables, and bounded socket queues without overflow. */
    }

    requirement def <'VICTORIOS-SRV-NET-001-06'> NetServerProtocolSafetyLeaf06 {
        @NormativeRef {
            'standard' = "IEEE Std 1003.1-2024";
            volume = "XSH";
            clause = "Sec. 2.10";
            normType = "shall";
        }
        doc /* The hostname resolver shall parse IPv4 addresses and hosts entries within caller buffer limits. */
    }

    requirement def <'VICTORIOS-SRV-NET-001-07'> NetServerProtocolSafetyLeaf07 {
        @NormativeRef {
            'standard' = "IEEE Std 1003.1-2024";
            volume = "XSH";
            clause = "Sec. 2.10";
            normType = "shall";
        }
        doc /* The socket client library shall marshal socket syscalls, address lengths, and timeout options safely. */
    }

    requirement def <'VICTORIOS-SRV-BLK-001-01'> BlkServerAhciSafetyLeaf01 {
        @NormativeRef {
            'standard' = "VICTORIOS-SEC";
            volume = "Userspace";
            clause = "VICTORIOS-SRV-BLK-001";
            normType = "shall";
        }
        doc /* The block server shall authenticate VFS requests and enforce sector bounds on storage IPC. */
    }

    requirement def <'VICTORIOS-SRV-BLK-001-02'> BlkServerAhciSafetyLeaf02 {
        @NormativeRef {
            'standard' = "VICTORIOS-SEC";
            volume = "Userspace";
            clause = "VICTORIOS-SRV-BLK-001";
            normType = "shall";
        }
        doc /* The AHCI driver shall validate port slots, LBA ranges, DMA transfer sizes, and cache flushes. */
    }

    requirement def <'VICTORIOS-SRV-DRV-001-01'> DrvServerHardwareIsolationLeaf01 {
        @NormativeRef {
            'standard' = "VICTORIOS-SEC";
            volume = "Userspace";
            clause = "VICTORIOS-SRV-DRV-001";
            normType = "shall";
        }
        doc /* The driver server shall isolate serial, framebuffer terminal, keyboard, RTC, and ramdisk access behind Ring-3 IPC. */
    }

    requirement def <'VICTORIOS-SRV-DRV-001-02'> DrvServerHardwareIsolationLeaf02 {
        @NormativeRef {
            'standard' = "VICTORIOS-SEC";
            volume = "Userspace";
            clause = "VICTORIOS-SRV-DRV-001";
            normType = "shall";
        }
        doc /* The CMOS RTC driver shall decode binary and BCD calendar registers with rollover retry protection. */
    }

    requirement def <'VICTORIOS-SRV-DRV-001-03'> DrvServerHardwareIsolationLeaf03 {
        @NormativeRef {
            'standard' = "VICTORIOS-SEC";
            volume = "Userspace";
            clause = "VICTORIOS-SRV-DRV-001";
            normType = "shall";
        }
        doc /* The serial console driver shall enforce bounded character transfers on COM1 port registers. */
    }

    requirement def <'VICTORIOS-SRV-POSIX-001-09'> PosixServerStateMachinesLeaf09 {
        @NormativeRef {
            'standard' = "VICTORIOS-TCB";
            volume = "Assurance Boundary";
            clause = "VICTORIOS-TCB-005";
            normType = "shall";
        }
        doc /* The POSIX server internal header shall declare shared server state and lock order. */
    }

    requirement def <'VICTORIOS-SRV-POSIX-001-10'> PosixServerStateMachinesLeaf10 {
        @NormativeRef {
            'standard' = "VICTORIOS-TCB";
            volume = "Assurance Boundary";
            clause = "VICTORIOS-TCB-005";
            normType = "shall";
        }
        doc /* The POSIX descriptor unit shall dispatch file descriptor lifecycle IPC operations. */
    }

    requirement def <'VICTORIOS-SRV-POSIX-001-11'> PosixServerStateMachinesLeaf11 {
        @NormativeRef {
            'standard' = "VICTORIOS-TCB";
            volume = "Assurance Boundary";
            clause = "VICTORIOS-TCB-005";
            normType = "shall";
        }
        doc /* The POSIX filesystem unit shall forward validated filesystem IPC requests. */
    }

    requirement def <'VICTORIOS-SRV-POSIX-001-12'> PosixServerStateMachinesLeaf12 {
        @NormativeRef {
            'standard' = "VICTORIOS-TCB";
            volume = "Assurance Boundary";
            clause = "VICTORIOS-TCB-005";
            normType = "shall";
        }
        doc /* The POSIX helper unit shall validate shared server request fields and credentials. */
    }

    requirement def <'VICTORIOS-SRV-POSIX-001-13'> PosixServerStateMachinesLeaf13 {
        @NormativeRef {
            'standard' = "VICTORIOS-TCB";
            volume = "Assurance Boundary";
            clause = "VICTORIOS-TCB-005";
            normType = "shall";
        }
        doc /* The POSIX IPC unit shall dispatch message queue and System V IPC requests. */
    }

    requirement def <'VICTORIOS-SRV-POSIX-001-14'> PosixServerStateMachinesLeaf14 {
        @NormativeRef {
            'standard' = "VICTORIOS-TCB";
            volume = "Assurance Boundary";
            clause = "VICTORIOS-TCB-005";
            normType = "shall";
        }
        doc /* The POSIX network unit shall route socket and loopback IPC requests safely. */
    }

    requirement def <'VICTORIOS-SRV-POSIX-001-15'> PosixServerStateMachinesLeaf15 {
        @NormativeRef {
            'standard' = "VICTORIOS-TCB";
            volume = "Assurance Boundary";
            clause = "VICTORIOS-TCB-005";
            normType = "shall";
        }
        doc /* The POSIX pipe unit shall dispatch pipe and pseudoterminal IPC operations. */
    }

    requirement def <'VICTORIOS-SRV-POSIX-001-16'> PosixServerStateMachinesLeaf16 {
        @NormativeRef {
            'standard' = "VICTORIOS-TCB";
            volume = "Assurance Boundary";
            clause = "VICTORIOS-TCB-005";
            normType = "shall";
        }
        doc /* The POSIX procfs unit shall serve authorised process inspection IPC queries. */
    }

    requirement def <'VICTORIOS-SRV-POSIX-001-17'> PosixServerStateMachinesLeaf17 {
        @NormativeRef {
            'standard' = "VICTORIOS-TCB";
            volume = "Assurance Boundary";
            clause = "VICTORIOS-TCB-005";
            normType = "shall";
        }
        doc /* The POSIX process unit shall dispatch fork, exec, exit, wait, and signal operations. */
    }

    requirement def <'VICTORIOS-SRV-VFS-001-08'> VfsPathnameAndDacSafetyLeaf08 {
        @NormativeRef {
            'standard' = "IEEE Std 1003.1-2024";
            volume = "XBD";
            clause = "Sec. 4.16";
            normType = "shall";
        }
        doc /* The ext2 layout header shall define superblock, group-descriptor, inode, and directory entry structures with static bounds. */
    }

    requirement def <'VICTORIOS-SRV-VFS-001-09'> VfsPathnameAndDacSafetyLeaf09 {
        @NormativeRef {
            'standard' = "IEEE Std 1003.1-2024";
            volume = "XBD";
            clause = "Sec. 4.16";
            normType = "shall";
        }
        doc /* The ext2 sector cache shall bound dirty buffers, coalesce block writes, and flush sectors deterministically. */
    }

    requirement def <'VICTORIOS-SRV-VFS-001-10'> VfsPathnameAndDacSafetyLeaf10 {
        @NormativeRef {
            'standard' = "IEEE Std 1003.1-2024";
            volume = "XBD";
            clause = "Sec. 4.16";
            normType = "shall";
        }
        doc /* The ext2 allocator shall manage block bitmaps, inode bitmaps, and indirect block chains without out-of-bounds access. */
    }

    requirement def <'VICTORIOS-SRV-VFS-001-11'> VfsPathnameAndDacSafetyLeaf11 {
        @NormativeRef {
            'standard' = "IEEE Std 1003.1-2024";
            volume = "XBD";
            clause = "Sec. 4.16";
            normType = "shall";
        }
        doc /* The ext2 directory module shall look up entries, insert records, and unlink names within block boundaries. */
    }

    requirement def <'VICTORIOS-SRV-VFS-001-12'> VfsPathnameAndDacSafetyLeaf12 {
        @NormativeRef {
            'standard' = "IEEE Std 1003.1-2024";
            volume = "XBD";
            clause = "Sec. 4.16";
            normType = "shall";
        }
        doc /* The VFS type header shall define bounded inode, mount-point, descriptor, and file-attribute records. */
    }

    requirement def <'VICTORIOS-SRV-VFS-001-13'> VfsPathnameAndDacSafetyLeaf13 {
        @NormativeRef {
            'standard' = "IEEE Std 1003.1-2024";
            volume = "XBD";
            clause = "Sec. 4.16";
            normType = "shall";
        }
        doc /* The VFS path resolver shall normalise relative components, cross mount points, and bound symbolic-link depth. */
    }

    requirement def <'VICTORIOS-SRV-VFS-001-14'> VfsPathnameAndDacSafetyLeaf14 {
        @NormativeRef {
            'standard' = "IEEE Std 1003.1-2024";
            volume = "XBD";
            clause = "Sec. 4.16";
            normType = "shall";
        }
        doc /* The VFS mutation module shall execute file creation, directory updates, and size truncation with rollback safety. */
    }

    requirement def <'VICTORIOS-SRV-NET-001-08'> NetServerProtocolSafetyLeaf08 {
        @NormativeRef {
            'standard' = "IEEE Std 1003.1-2024";
            volume = "XSH";
            clause = "Sec. 2.10";
            normType = "shall";
        }
        doc /* The network wire header shall define Ethernet, ARP, IPv4, ICMP, UDP, and TCP packet layouts. */
    }

    requirement def <'VICTORIOS-SRV-NET-001-09'> NetServerProtocolSafetyLeaf09 {
        @NormativeRef {
            'standard' = "IEEE Std 1003.1-2024";
            volume = "XSH";
            clause = "Sec. 2.10";
            normType = "shall";
        }
        doc /* The network socket-types header shall define bounded packet rings, ARP entries, route records, and socket descriptors. */
    }

    requirement def <'VICTORIOS-SRV-NET-001-10'> NetServerProtocolSafetyLeaf10 {
        @NormativeRef {
            'standard' = "IEEE Std 1003.1-2024";
            volume = "XSH";
            clause = "Sec. 2.10";
            normType = "shall";
        }
        doc /* The TCP state engine shall validate sequence windows, advance connection states, and construct outbound segments. */
    }

    requirement def <'VICTORIOS-SRV-NET-001-11'> NetServerProtocolSafetyLeaf11 {
        @NormativeRef {
            'standard' = "IEEE Std 1003.1-2024";
            volume = "XSH";
            clause = "Sec. 2.10";
            normType = "shall";
        }
        doc /* The IPv4 and UDP module shall resolve ARP neighbours, route datagrams, and enqueue bounded socket payloads. */
    }

    requirement def <'VICTORIOS-SRV-POSIX-001-18'> PosixServerStateMachinesLeaf18 {
        @NormativeRef {
            'standard' = "IEEE Std 1003.1-2024";
            volume = "XSH";
            clause = "Sec. 2.4";
            normType = "shall";
        }
        doc /* The message-queue types header shall define bounded priority nodes, queue attributes, and descriptor limits. */
    }

    requirement def <'VICTORIOS-SRV-POSIX-001-19'> PosixServerStateMachinesLeaf19 {
        @NormativeRef {
            'standard' = "IEEE Std 1003.1-2024";
            volume = "XSH";
            clause = "Sec. 2.4";
            normType = "shall";
        }
        doc /* The pseudoterminal line discipline shall process canonical editing, echo formatting, and job-control signal characters. */
    }

    requirement def <'VICTORIOS-SRV-POSIX-001-20'> PosixServerStateMachinesLeaf20 {
        @NormativeRef {
            'standard' = "IEEE Std 1003.1-2024";
            volume = "XSH";
            clause = "Sec. 2.4";
            normType = "shall";
        }
        doc /* The System V semaphore and message module shall enforce atomic semaphore updates and bounded message queues. */
    }

    requirement def <'VICTORIOS-SRV-VFS-001-15'> VfsPathnameAndDacSafetyLeaf15 {
        @NormativeRef {
            'standard' = "VICTORIOS-TCB";
            volume = "Assurance Boundary";
            clause = "VICTORIOS-TCB-005";
            normType = "shall";
        }
        doc /* The VFS handler unit shall execute directory traversal, metadata mutation, and ext2 flush IPC requests. */
    }

    requirement def <'VICTORIOS-SRV-POSIX-001-21'> PosixServerStateMachinesLeaf21 {
        @NormativeRef {
            'standard' = "VICTORIOS-TCB";
            volume = "Assurance Boundary";
            clause = "VICTORIOS-TCB-005";
            normType = "shall";
        }
        doc /* The POSIX poll-and-lock unit shall execute descriptor readiness polling, fcntl advisory locks, and descriptor duplication. */
    }

    requirement def <'VICTORIOS-SRV-POSIX-001-22'> PosixServerStateMachinesLeaf22 {
        @NormativeRef {
            'standard' = "VICTORIOS-TCB";
            volume = "Assurance Boundary";
            clause = "VICTORIOS-TCB-005";
            normType = "shall";
        }
        doc /* The POSIX path-stat unit shall resolve directory-relative paths and forward metadata IPC requests to VFS. */
    }

    requirement def <'VICTORIOS-SRV-POSIX-001-23'> PosixServerStateMachinesLeaf23 {
        @NormativeRef {
            'standard' = "VICTORIOS-TCB";
            volume = "Assurance Boundary";
            clause = "VICTORIOS-TCB-005";
            normType = "shall";
        }
        doc /* The POSIX wait-signal unit shall coordinate child reaping, process-group transitions, and inter-process signal delivery. */
    }

    requirement def <'VICTORIOS-SRV-NET-001-12'> NetServerProtocolSafetyLeaf12 {
        @NormativeRef {
            'standard' = "VICTORIOS-TCB";
            volume = "Assurance Boundary";
            clause = "VICTORIOS-TCB-005";
            normType = "shall";
        }
        doc /* The host-database unit shall parse static host files, service entries, and local network interface records. */
    }

    requirement def <'VICTORIOS-SRV-NET-001-13'> NetServerProtocolSafetyLeaf13 {
        @NormativeRef {
            'standard' = "VICTORIOS-TCB";
            volume = "Assurance Boundary";
            clause = "VICTORIOS-TCB-005";
            normType = "shall";
        }
        doc /* The socket `I/O` unit shall marshal `sendmsg`, `recvmsg`, scatter-gather vectors, `SCM_RIGHTS` control payloads, and network byte-order conversions. */
    }
}
