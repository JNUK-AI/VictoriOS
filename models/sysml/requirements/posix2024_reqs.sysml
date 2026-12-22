package VictoriosPosix2024Requirements {
    doc /* POSIX.1-2024 (Issue 8) and ISO C17 compliance delta requirements. */
    private import VictoriosNormativeRef::*;

    requirement def <'POSIX-2024-FTM-001'> FeatureTestMacros {
        @NormativeRef {
            'standard' = "IEEE Std 1003.1-2024";
            volume = "XBD";
            clause = "Sec. 2.2.1";
            normType = "shall";
        }
        doc /* Define _POSIX_C_SOURCE as 202405L, _XOPEN_SOURCE as 800, and _POSIX_VERSION as 202405L. */
    }

    requirement def <'POSIX-2024-REM-001'> RemovedIssue7Interfaces {
        @NormativeRef {
            'standard' = "IEEE Std 1003.1-2024";
            volume = "XSH";
            clause = "Sec. 1.7";
            normType = "shall";
        }
        doc /* Gate removed Issue 7 interfaces (vfork, ftw, asctime_r, ctime_r, gethostbyname, ulimit) behind legacy guards. */
    }

    requirement def <'POSIX-2024-C17-001'> IsoC17Headers {
        @NormativeRef {
            'standard' = "ISO/IEC 9899:2018";
            volume = "C17";
            clause = "Sec. 7.15 / 7.17 / 7.23 / 7.26 / 7.28";
            normType = "shall";
        }
        doc /* Provide ISO C17 headers and seed libc.so stack-protector canaries before dynamic constructor execution. */
    }

    requirement def <'POSIX-2024-C17-002'> IsoC17Functions {
        @NormativeRef {
            'standard' = "ISO/IEC 9899:2018";
            volume = "C17";
            clause = "Sec. 7.22.3.1 / 7.22.4.7 / 7.27.2.5";
            normType = "shall";
        }
        doc /* Implement aligned_alloc, quick_exit, at_quick_exit, and timespec_get with double-free guards on over-aligned and direct-mapped heap allocations. */
    }

    requirement def <'POSIX-2024-STR-001'> BoundedStringAndMemoryApis {
        @NormativeRef {
            'standard' = "IEEE Std 1003.1-2024";
            volume = "XSH";
            clause = "Sec. 3";
            normType = "shall";
        }
        doc /* Implement strlcpy, strlcat, wcslcpy, wcslcat, memmem, qsort_r, reallocarray, asprintf, vasprintf, explicit_bzero, checked scanf %m allocations, and locked stdio streams. */
    }

    requirement def <'POSIX-2024-FD-001'> CloseOnForkFlags {
        @NormativeRef {
            'standard' = "IEEE Std 1003.1-2024";
            volume = "XSH";
            clause = "Sec. 2.5.1";
            normType = "shall";
        }
        doc /* Implement FD_CLOFORK, O_CLOFORK, F_DUPFD_CLOFORK, SOCK_CLOFORK, and MSG_CMSG_CLOFORK across servers. */
    }

    requirement def <'POSIX-2024-FD-002'> AtomicFdCreationApis {
        @NormativeRef {
            'standard' = "IEEE Std 1003.1-2024";
            volume = "XSH";
            clause = "pipe / dup / accept / mkstemp / socket";
            normType = "shall";
        }
        doc /* Implement pipe2, dup3, accept4, mkostemp, SOCK_CLOEXEC, and SOCK_NONBLOCK. */
    }

    requirement def <'POSIX-2024-FS-001'> Issue8FsSpawnAndDevctlApis {
        @NormativeRef {
            'standard' = "IEEE Std 1003.1-2024";
            volume = "XSH";
            clause = "close / posix_getdents / posix_spawn_file_actions_addchdir / posix_devctl";
            normType = "shall";
        }
        doc /* Implement posix_close, POSIX_CLOSE_RESTART, posix_getdents, spawn addchdir/addfchdir, and posix_devctl. */
    }

    requirement def <'POSIX-2024-SYNC-001'> ClockWaitSyncApis {
        @NormativeRef {
            'standard' = "IEEE Std 1003.1-2024";
            volume = "XSH";
            clause = "pthread_cond_clockwait / sem_clockwait / mq_clockreceive";
            normType = "shall";
        }
        doc /* Implement pthread_cond_clockwait, pthread_mutex_clocklock, rwlock clocklocks, sem_clockwait, mq_clock*, pthread stack guard pages, and exit-synchronized detached stack reclamation. */
    }

    requirement def <'POSIX-2024-SEC-001'> GetentropyCsprng {
        @NormativeRef {
            'standard' = "IEEE Std 1003.1-2024";
            volume = "XSH";
            clause = "getentropy";
            normType = "shall";
        }
        doc /* Implement getentropy backed by a 256-bit ChaCha20 CSPRNG seeded from EFI_RNG_PROTOCOL, RDSEED/RDRAND, and interrupt jitter returning up to 256 bytes. */
    }

    requirement def <'POSIX-2024-SIG-001'> SignalPollPtyAndLoaderApis {
        @NormativeRef {
            'standard' = "IEEE Std 1003.1-2024";
            volume = "XSH";
            clause = "sig2str / ppoll / ptsname / dladdr / realpath";
            normType = "shall";
        }
        doc /* Implement sig2str, str2sig, ppoll, ptsname_r, dladdr, <libintl.h>, and audit <endian.h> and realpath(NULL). */
    }

    requirement def <'POSIX-2024-SH-001'> Issue8ShellCompliance {
        @NormativeRef {
            'standard' = "IEEE Std 1003.1-2024";
            volume = "XCU";
            clause = "Sec. 2.2.4 / set / read";
            normType = "shall";
        }
        doc /* Support Issue 8 shell features ($'...' quoting, set -o pipefail, read -d), bounded regex depth, and non-aliasing wordexp flags. */
    }
}
