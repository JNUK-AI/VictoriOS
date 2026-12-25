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
        doc /* Headers shall define the standard feature-test macros for the 2024 issue. */
    }

    requirement def <'POSIX-2024-REM-001'> RemovedIssue7Interfaces {
        @NormativeRef {
            'standard' = "IEEE Std 1003.1-2024";
            volume = "XSH";
            clause = "Sec. 1.7";
            normType = "shall";
        }
        doc /* Headers shall gate removed legacy interfaces behind compatibility feature guards. */
    }

    requirement def <'POSIX-2024-C17-001'> IsoC17Headers {
        @NormativeRef {
            'standard' = "ISO/IEC 9899:2018";
            volume = "C17";
            clause = "Sec. 7.15 / 7.17 / 7.23 / 7.26 / 7.28";
            normType = "shall";
        }
        doc /* The C library shall provide standard headers and seed dynamic stack canaries. */
    }

    requirement def <'POSIX-2024-C17-002'> IsoC17Functions {
        @NormativeRef {
            'standard' = "ISO/IEC 9899:2018";
            volume = "C17";
            clause = "Sec. 7.22.3.1 / 7.22.4.7 / 7.27.2.5";
            normType = "shall";
        }
        doc /* The C library shall implement aligned allocation, quick exit, and clock retrieval safely. */
    }

    requirement def <'POSIX-2024-STR-001'> BoundedStringAndMemoryApis {
        @NormativeRef {
            'standard' = "IEEE Std 1003.1-2024";
            volume = "XSH";
            clause = "Sec. 3";
            normType = "shall";
        }
        doc /* The C library shall provide bounded string, memory, sorting, and stream helpers. */
    }

    requirement def <'POSIX-2024-FD-001'> CloseOnForkFlags {
        @NormativeRef {
            'standard' = "IEEE Std 1003.1-2024";
            volume = "XSH";
            clause = "Sec. 2.5.1";
            normType = "shall";
        }
        doc /* Servers shall preserve close-on-fork descriptor flags across file and socket operations. */
    }

    requirement def <'POSIX-2024-FD-002'> AtomicFdCreationApis {
        @NormativeRef {
            'standard' = "IEEE Std 1003.1-2024";
            volume = "XSH";
            clause = "pipe / dup / accept / mkstemp / socket";
            normType = "shall";
        }
        doc /* The C library shall implement atomic descriptor creation flags without race windows. */
    }

    requirement def <'POSIX-2024-FS-001'> Issue8FsSpawnAndDevctlApis {
        @NormativeRef {
            'standard' = "IEEE Std 1003.1-2024";
            volume = "XSH";
            clause = "close / posix_getdents / posix_spawn_file_actions_addchdir / posix_devctl";
            normType = "shall";
        }
        doc /* The C library shall provide restart-safe close, directory reads, and device control. */
    }

    requirement def <'POSIX-2024-SYNC-001'> ClockWaitSyncApis {
        @NormativeRef {
            'standard' = "IEEE Std 1003.1-2024";
            volume = "XSH";
            clause = "pthread_cond_clockwait / sem_clockwait / mq_clockreceive";
            normType = "shall";
        }
        doc /* The C library shall implement clock-based waits, guard pages, and safe stack reclamation. */
    }

    requirement def <'POSIX-2024-SEC-001'> GetentropyCsprng {
        @NormativeRef {
            'standard' = "IEEE Std 1003.1-2024";
            volume = "XSH";
            clause = "getentropy";
            normType = "shall";
        }
        doc /* The entropy interface shall return up to 256 random bytes from a seeded generator. */
    }

    requirement def <'POSIX-2024-SIG-001'> SignalPollPtyAndLoaderApis {
        @NormativeRef {
            'standard' = "IEEE Std 1003.1-2024";
            volume = "XSH";
            clause = "sig2str / ppoll / ptsname / dladdr / realpath";
            normType = "shall";
        }
        doc /* The C library shall implement signal naming, timed polling, terminals, and loader queries. */
    }

    requirement def <'POSIX-2024-SH-001'> Issue8ShellCompliance {
        @NormativeRef {
            'standard' = "IEEE Std 1003.1-2024";
            volume = "XCU";
            clause = "Sec. 2.2.4 / set / read";
            normType = "shall";
        }
        doc /* The shell shall support Issue 8 quoting, pipeline status, and bounded pattern expansion. */
    }

    requirement def <'POSIX-2024-REM-001-01'> RemovedIssue7InterfacesLeaf01 {
        @NormativeRef {
            'standard' = "IEEE Std 1003.1-2024";
            volume = "XSH";
            clause = "Sec. 1.7";
            normType = "shall";
        }
        doc /* Header `aio.h` shall enforce POSIX.1-2024 feature-test macro visibility and omit removed legacy interfaces. */
    }

    requirement def <'POSIX-2024-REM-001-02'> RemovedIssue7InterfacesLeaf02 {
        @NormativeRef {
            'standard' = "IEEE Std 1003.1-2024";
            volume = "XSH";
            clause = "Sec. 1.7";
            normType = "shall";
        }
        doc /* Header `alloca.h` shall enforce POSIX.1-2024 feature-test macro visibility and omit removed legacy interfaces. */
    }

    requirement def <'POSIX-2024-REM-001-03'> RemovedIssue7InterfacesLeaf03 {
        @NormativeRef {
            'standard' = "IEEE Std 1003.1-2024";
            volume = "XSH";
            clause = "Sec. 1.7";
            normType = "shall";
        }
        doc /* Header `arpa/inet.h` shall enforce POSIX.1-2024 feature-test macro visibility and omit removed legacy interfaces. */
    }

    requirement def <'POSIX-2024-REM-001-04'> RemovedIssue7InterfacesLeaf04 {
        @NormativeRef {
            'standard' = "IEEE Std 1003.1-2024";
            volume = "XSH";
            clause = "Sec. 1.7";
            normType = "shall";
        }
        doc /* Header `assert.h` shall enforce POSIX.1-2024 feature-test macro visibility and omit removed legacy interfaces. */
    }

    requirement def <'POSIX-2024-REM-001-05'> RemovedIssue7InterfacesLeaf05 {
        @NormativeRef {
            'standard' = "IEEE Std 1003.1-2024";
            volume = "XSH";
            clause = "Sec. 1.7";
            normType = "shall";
        }
        doc /* Header `byteswap.h` shall enforce POSIX.1-2024 feature-test macro visibility and omit removed legacy interfaces. */
    }

    requirement def <'POSIX-2024-REM-001-06'> RemovedIssue7InterfacesLeaf06 {
        @NormativeRef {
            'standard' = "IEEE Std 1003.1-2024";
            volume = "XSH";
            clause = "Sec. 1.7";
            normType = "shall";
        }
        doc /* Header `complex.h` shall enforce POSIX.1-2024 feature-test macro visibility and omit removed legacy interfaces. */
    }

    requirement def <'POSIX-2024-REM-001-07'> RemovedIssue7InterfacesLeaf07 {
        @NormativeRef {
            'standard' = "IEEE Std 1003.1-2024";
            volume = "XSH";
            clause = "Sec. 1.7";
            normType = "shall";
        }
        doc /* Header `cpio.h` shall enforce POSIX.1-2024 feature-test macro visibility and omit removed legacy interfaces. */
    }

    requirement def <'POSIX-2024-REM-001-08'> RemovedIssue7InterfacesLeaf08 {
        @NormativeRef {
            'standard' = "IEEE Std 1003.1-2024";
            volume = "XSH";
            clause = "Sec. 1.7";
            normType = "shall";
        }
        doc /* Header `ctype.h` shall enforce POSIX.1-2024 feature-test macro visibility and omit removed legacy interfaces. */
    }

    requirement def <'POSIX-2024-REM-001-09'> RemovedIssue7InterfacesLeaf09 {
        @NormativeRef {
            'standard' = "IEEE Std 1003.1-2024";
            volume = "XSH";
            clause = "Sec. 1.7";
            normType = "shall";
        }
        doc /* Header `devctl.h` shall enforce POSIX.1-2024 feature-test macro visibility and omit removed legacy interfaces. */
    }

    requirement def <'POSIX-2024-REM-001-10'> RemovedIssue7InterfacesLeaf10 {
        @NormativeRef {
            'standard' = "IEEE Std 1003.1-2024";
            volume = "XSH";
            clause = "Sec. 1.7";
            normType = "shall";
        }
        doc /* Header `dirent.h` shall enforce POSIX.1-2024 feature-test macro visibility and omit removed legacy interfaces. */
    }

    requirement def <'POSIX-2024-REM-001-11'> RemovedIssue7InterfacesLeaf11 {
        @NormativeRef {
            'standard' = "IEEE Std 1003.1-2024";
            volume = "XSH";
            clause = "Sec. 1.7";
            normType = "shall";
        }
        doc /* Header `dlfcn.h` shall enforce POSIX.1-2024 feature-test macro visibility and omit removed legacy interfaces. */
    }

    requirement def <'POSIX-2024-REM-001-12'> RemovedIssue7InterfacesLeaf12 {
        @NormativeRef {
            'standard' = "IEEE Std 1003.1-2024";
            volume = "XSH";
            clause = "Sec. 1.7";
            normType = "shall";
        }
        doc /* Header `endian.h` shall enforce POSIX.1-2024 feature-test macro visibility and omit removed legacy interfaces. */
    }

    requirement def <'POSIX-2024-REM-001-13'> RemovedIssue7InterfacesLeaf13 {
        @NormativeRef {
            'standard' = "IEEE Std 1003.1-2024";
            volume = "XSH";
            clause = "Sec. 1.7";
            normType = "shall";
        }
        doc /* Header `errno.h` shall enforce POSIX.1-2024 feature-test macro visibility and omit removed legacy interfaces. */
    }

    requirement def <'POSIX-2024-REM-001-14'> RemovedIssue7InterfacesLeaf14 {
        @NormativeRef {
            'standard' = "IEEE Std 1003.1-2024";
            volume = "XSH";
            clause = "Sec. 1.7";
            normType = "shall";
        }
        doc /* Header `fcntl.h` shall enforce POSIX.1-2024 feature-test macro visibility and omit removed legacy interfaces. */
    }

    requirement def <'POSIX-2024-REM-001-15'> RemovedIssue7InterfacesLeaf15 {
        @NormativeRef {
            'standard' = "IEEE Std 1003.1-2024";
            volume = "XSH";
            clause = "Sec. 1.7";
            normType = "shall";
        }
        doc /* Header `features.h` shall enforce POSIX.1-2024 feature-test macro visibility and omit removed legacy interfaces. */
    }

    requirement def <'POSIX-2024-REM-001-16'> RemovedIssue7InterfacesLeaf16 {
        @NormativeRef {
            'standard' = "IEEE Std 1003.1-2024";
            volume = "XSH";
            clause = "Sec. 1.7";
            normType = "shall";
        }
        doc /* Header `fenv.h` shall enforce POSIX.1-2024 feature-test macro visibility and omit removed legacy interfaces. */
    }

    requirement def <'POSIX-2024-REM-001-17'> RemovedIssue7InterfacesLeaf17 {
        @NormativeRef {
            'standard' = "IEEE Std 1003.1-2024";
            volume = "XSH";
            clause = "Sec. 1.7";
            normType = "shall";
        }
        doc /* Header `fmtmsg.h` shall enforce POSIX.1-2024 feature-test macro visibility and omit removed legacy interfaces. */
    }

    requirement def <'POSIX-2024-REM-001-18'> RemovedIssue7InterfacesLeaf18 {
        @NormativeRef {
            'standard' = "IEEE Std 1003.1-2024";
            volume = "XSH";
            clause = "Sec. 1.7";
            normType = "shall";
        }
        doc /* Header `fnmatch.h` shall enforce POSIX.1-2024 feature-test macro visibility and omit removed legacy interfaces. */
    }

    requirement def <'POSIX-2024-REM-001-19'> RemovedIssue7InterfacesLeaf19 {
        @NormativeRef {
            'standard' = "IEEE Std 1003.1-2024";
            volume = "XSH";
            clause = "Sec. 1.7";
            normType = "shall";
        }
        doc /* Header `ftw.h` shall enforce POSIX.1-2024 feature-test macro visibility and omit removed legacy interfaces. */
    }

    requirement def <'POSIX-2024-REM-001-20'> RemovedIssue7InterfacesLeaf20 {
        @NormativeRef {
            'standard' = "IEEE Std 1003.1-2024";
            volume = "XSH";
            clause = "Sec. 1.7";
            normType = "shall";
        }
        doc /* Header `getopt.h` shall enforce POSIX.1-2024 feature-test macro visibility and omit removed legacy interfaces. */
    }

    requirement def <'POSIX-2024-REM-001-21'> RemovedIssue7InterfacesLeaf21 {
        @NormativeRef {
            'standard' = "IEEE Std 1003.1-2024";
            volume = "XSH";
            clause = "Sec. 1.7";
            normType = "shall";
        }
        doc /* Header `glob.h` shall enforce POSIX.1-2024 feature-test macro visibility and omit removed legacy interfaces. */
    }

    requirement def <'POSIX-2024-REM-001-22'> RemovedIssue7InterfacesLeaf22 {
        @NormativeRef {
            'standard' = "IEEE Std 1003.1-2024";
            volume = "XSH";
            clause = "Sec. 1.7";
            normType = "shall";
        }
        doc /* Header `grp.h` shall enforce POSIX.1-2024 feature-test macro visibility and omit removed legacy interfaces. */
    }

    requirement def <'POSIX-2024-REM-001-23'> RemovedIssue7InterfacesLeaf23 {
        @NormativeRef {
            'standard' = "IEEE Std 1003.1-2024";
            volume = "XSH";
            clause = "Sec. 1.7";
            normType = "shall";
        }
        doc /* Header `iconv.h` shall enforce POSIX.1-2024 feature-test macro visibility and omit removed legacy interfaces. */
    }

    requirement def <'POSIX-2024-REM-001-24'> RemovedIssue7InterfacesLeaf24 {
        @NormativeRef {
            'standard' = "IEEE Std 1003.1-2024";
            volume = "XSH";
            clause = "Sec. 1.7";
            normType = "shall";
        }
        doc /* Header `inttypes.h` shall enforce POSIX.1-2024 feature-test macro visibility and omit removed legacy interfaces. */
    }

    requirement def <'POSIX-2024-REM-001-25'> RemovedIssue7InterfacesLeaf25 {
        @NormativeRef {
            'standard' = "IEEE Std 1003.1-2024";
            volume = "XSH";
            clause = "Sec. 1.7";
            normType = "shall";
        }
        doc /* Header `langinfo.h` shall enforce POSIX.1-2024 feature-test macro visibility and omit removed legacy interfaces. */
    }

    requirement def <'POSIX-2024-REM-001-26'> RemovedIssue7InterfacesLeaf26 {
        @NormativeRef {
            'standard' = "IEEE Std 1003.1-2024";
            volume = "XSH";
            clause = "Sec. 1.7";
            normType = "shall";
        }
        doc /* Header `libgen.h` shall enforce POSIX.1-2024 feature-test macro visibility and omit removed legacy interfaces. */
    }

    requirement def <'POSIX-2024-REM-001-27'> RemovedIssue7InterfacesLeaf27 {
        @NormativeRef {
            'standard' = "IEEE Std 1003.1-2024";
            volume = "XSH";
            clause = "Sec. 1.7";
            normType = "shall";
        }
        doc /* Header `libintl.h` shall enforce POSIX.1-2024 feature-test macro visibility and omit removed legacy interfaces. */
    }

    requirement def <'POSIX-2024-REM-001-28'> RemovedIssue7InterfacesLeaf28 {
        @NormativeRef {
            'standard' = "IEEE Std 1003.1-2024";
            volume = "XSH";
            clause = "Sec. 1.7";
            normType = "shall";
        }
        doc /* Header `limits.h` shall enforce POSIX.1-2024 feature-test macro visibility and omit removed legacy interfaces. */
    }

    requirement def <'POSIX-2024-REM-001-29'> RemovedIssue7InterfacesLeaf29 {
        @NormativeRef {
            'standard' = "IEEE Std 1003.1-2024";
            volume = "XSH";
            clause = "Sec. 1.7";
            normType = "shall";
        }
        doc /* Header `locale.h` shall enforce POSIX.1-2024 feature-test macro visibility and omit removed legacy interfaces. */
    }

    requirement def <'POSIX-2024-REM-001-30'> RemovedIssue7InterfacesLeaf30 {
        @NormativeRef {
            'standard' = "IEEE Std 1003.1-2024";
            volume = "XSH";
            clause = "Sec. 1.7";
            normType = "shall";
        }
        doc /* Header `malloc.h` shall enforce POSIX.1-2024 feature-test macro visibility and omit removed legacy interfaces. */
    }

    requirement def <'POSIX-2024-REM-001-31'> RemovedIssue7InterfacesLeaf31 {
        @NormativeRef {
            'standard' = "IEEE Std 1003.1-2024";
            volume = "XSH";
            clause = "Sec. 1.7";
            normType = "shall";
        }
        doc /* Header `math.h` shall enforce POSIX.1-2024 feature-test macro visibility and omit removed legacy interfaces. */
    }

    requirement def <'POSIX-2024-REM-001-32'> RemovedIssue7InterfacesLeaf32 {
        @NormativeRef {
            'standard' = "IEEE Std 1003.1-2024";
            volume = "XSH";
            clause = "Sec. 1.7";
            normType = "shall";
        }
        doc /* Header `mntent.h` shall enforce POSIX.1-2024 feature-test macro visibility and omit removed legacy interfaces. */
    }

    requirement def <'POSIX-2024-REM-001-33'> RemovedIssue7InterfacesLeaf33 {
        @NormativeRef {
            'standard' = "IEEE Std 1003.1-2024";
            volume = "XSH";
            clause = "Sec. 1.7";
            normType = "shall";
        }
        doc /* Header `monetary.h` shall enforce POSIX.1-2024 feature-test macro visibility and omit removed legacy interfaces. */
    }

    requirement def <'POSIX-2024-REM-001-34'> RemovedIssue7InterfacesLeaf34 {
        @NormativeRef {
            'standard' = "IEEE Std 1003.1-2024";
            volume = "XSH";
            clause = "Sec. 1.7";
            normType = "shall";
        }
        doc /* Header `mqueue.h` shall enforce POSIX.1-2024 feature-test macro visibility and omit removed legacy interfaces. */
    }

    requirement def <'POSIX-2024-REM-001-35'> RemovedIssue7InterfacesLeaf35 {
        @NormativeRef {
            'standard' = "IEEE Std 1003.1-2024";
            volume = "XSH";
            clause = "Sec. 1.7";
            normType = "shall";
        }
        doc /* Header `net/if.h` shall enforce POSIX.1-2024 feature-test macro visibility and omit removed legacy interfaces. */
    }

    requirement def <'POSIX-2024-REM-001-36'> RemovedIssue7InterfacesLeaf36 {
        @NormativeRef {
            'standard' = "IEEE Std 1003.1-2024";
            volume = "XSH";
            clause = "Sec. 1.7";
            normType = "shall";
        }
        doc /* Header `netdb.h` shall enforce POSIX.1-2024 feature-test macro visibility and omit removed legacy interfaces. */
    }

    requirement def <'POSIX-2024-REM-001-37'> RemovedIssue7InterfacesLeaf37 {
        @NormativeRef {
            'standard' = "IEEE Std 1003.1-2024";
            volume = "XSH";
            clause = "Sec. 1.7";
            normType = "shall";
        }
        doc /* Header `netinet/in.h` shall enforce POSIX.1-2024 feature-test macro visibility and omit removed legacy interfaces. */
    }

    requirement def <'POSIX-2024-REM-001-38'> RemovedIssue7InterfacesLeaf38 {
        @NormativeRef {
            'standard' = "IEEE Std 1003.1-2024";
            volume = "XSH";
            clause = "Sec. 1.7";
            normType = "shall";
        }
        doc /* Header `netinet/ip.h` shall enforce POSIX.1-2024 feature-test macro visibility and omit removed legacy interfaces. */
    }

    requirement def <'POSIX-2024-REM-001-39'> RemovedIssue7InterfacesLeaf39 {
        @NormativeRef {
            'standard' = "IEEE Std 1003.1-2024";
            volume = "XSH";
            clause = "Sec. 1.7";
            normType = "shall";
        }
        doc /* Header `netinet/ip_icmp.h` shall enforce POSIX.1-2024 feature-test macro visibility and omit removed legacy interfaces. */
    }

    requirement def <'POSIX-2024-REM-001-40'> RemovedIssue7InterfacesLeaf40 {
        @NormativeRef {
            'standard' = "IEEE Std 1003.1-2024";
            volume = "XSH";
            clause = "Sec. 1.7";
            normType = "shall";
        }
        doc /* Header `netinet/tcp.h` shall enforce POSIX.1-2024 feature-test macro visibility and omit removed legacy interfaces. */
    }

    requirement def <'POSIX-2024-REM-001-41'> RemovedIssue7InterfacesLeaf41 {
        @NormativeRef {
            'standard' = "IEEE Std 1003.1-2024";
            volume = "XSH";
            clause = "Sec. 1.7";
            normType = "shall";
        }
        doc /* Header `nl_types.h` shall enforce POSIX.1-2024 feature-test macro visibility and omit removed legacy interfaces. */
    }

    requirement def <'POSIX-2024-REM-001-42'> RemovedIssue7InterfacesLeaf42 {
        @NormativeRef {
            'standard' = "IEEE Std 1003.1-2024";
            volume = "XSH";
            clause = "Sec. 1.7";
            normType = "shall";
        }
        doc /* Header `paths.h` shall enforce POSIX.1-2024 feature-test macro visibility and omit removed legacy interfaces. */
    }

    requirement def <'POSIX-2024-REM-001-43'> RemovedIssue7InterfacesLeaf43 {
        @NormativeRef {
            'standard' = "IEEE Std 1003.1-2024";
            volume = "XSH";
            clause = "Sec. 1.7";
            normType = "shall";
        }
        doc /* Header `poll.h` shall enforce POSIX.1-2024 feature-test macro visibility and omit removed legacy interfaces. */
    }

    requirement def <'POSIX-2024-REM-001-44'> RemovedIssue7InterfacesLeaf44 {
        @NormativeRef {
            'standard' = "IEEE Std 1003.1-2024";
            volume = "XSH";
            clause = "Sec. 1.7";
            normType = "shall";
        }
        doc /* Header `pthread.h` shall enforce POSIX.1-2024 feature-test macro visibility and omit removed legacy interfaces. */
    }

    requirement def <'POSIX-2024-REM-001-45'> RemovedIssue7InterfacesLeaf45 {
        @NormativeRef {
            'standard' = "IEEE Std 1003.1-2024";
            volume = "XSH";
            clause = "Sec. 1.7";
            normType = "shall";
        }
        doc /* Header `pty.h` shall enforce POSIX.1-2024 feature-test macro visibility and omit removed legacy interfaces. */
    }

    requirement def <'POSIX-2024-REM-001-46'> RemovedIssue7InterfacesLeaf46 {
        @NormativeRef {
            'standard' = "IEEE Std 1003.1-2024";
            volume = "XSH";
            clause = "Sec. 1.7";
            normType = "shall";
        }
        doc /* Header `pwd.h` shall enforce POSIX.1-2024 feature-test macro visibility and omit removed legacy interfaces. */
    }

    requirement def <'POSIX-2024-REM-001-47'> RemovedIssue7InterfacesLeaf47 {
        @NormativeRef {
            'standard' = "IEEE Std 1003.1-2024";
            volume = "XSH";
            clause = "Sec. 1.7";
            normType = "shall";
        }
        doc /* Header `regex.h` shall enforce POSIX.1-2024 feature-test macro visibility and omit removed legacy interfaces. */
    }

    requirement def <'POSIX-2024-REM-001-48'> RemovedIssue7InterfacesLeaf48 {
        @NormativeRef {
            'standard' = "IEEE Std 1003.1-2024";
            volume = "XSH";
            clause = "Sec. 1.7";
            normType = "shall";
        }
        doc /* Header `resolv.h` shall enforce POSIX.1-2024 feature-test macro visibility and omit removed legacy interfaces. */
    }

    requirement def <'POSIX-2024-REM-001-49'> RemovedIssue7InterfacesLeaf49 {
        @NormativeRef {
            'standard' = "IEEE Std 1003.1-2024";
            volume = "XSH";
            clause = "Sec. 1.7";
            normType = "shall";
        }
        doc /* Header `sched.h` shall enforce POSIX.1-2024 feature-test macro visibility and omit removed legacy interfaces. */
    }

    requirement def <'POSIX-2024-REM-001-50'> RemovedIssue7InterfacesLeaf50 {
        @NormativeRef {
            'standard' = "IEEE Std 1003.1-2024";
            volume = "XSH";
            clause = "Sec. 1.7";
            normType = "shall";
        }
        doc /* Header `search.h` shall enforce POSIX.1-2024 feature-test macro visibility and omit removed legacy interfaces. */
    }

    requirement def <'POSIX-2024-REM-001-51'> RemovedIssue7InterfacesLeaf51 {
        @NormativeRef {
            'standard' = "IEEE Std 1003.1-2024";
            volume = "XSH";
            clause = "Sec. 1.7";
            normType = "shall";
        }
        doc /* Header `semaphore.h` shall enforce POSIX.1-2024 feature-test macro visibility and omit removed legacy interfaces. */
    }

    requirement def <'POSIX-2024-REM-001-52'> RemovedIssue7InterfacesLeaf52 {
        @NormativeRef {
            'standard' = "IEEE Std 1003.1-2024";
            volume = "XSH";
            clause = "Sec. 1.7";
            normType = "shall";
        }
        doc /* Header `setjmp.h` shall enforce POSIX.1-2024 feature-test macro visibility and omit removed legacy interfaces. */
    }

    requirement def <'POSIX-2024-REM-001-53'> RemovedIssue7InterfacesLeaf53 {
        @NormativeRef {
            'standard' = "IEEE Std 1003.1-2024";
            volume = "XSH";
            clause = "Sec. 1.7";
            normType = "shall";
        }
        doc /* Header `signal.h` shall enforce POSIX.1-2024 feature-test macro visibility and omit removed legacy interfaces. */
    }

    requirement def <'POSIX-2024-REM-001-54'> RemovedIssue7InterfacesLeaf54 {
        @NormativeRef {
            'standard' = "IEEE Std 1003.1-2024";
            volume = "XSH";
            clause = "Sec. 1.7";
            normType = "shall";
        }
        doc /* Header `spawn.h` shall enforce POSIX.1-2024 feature-test macro visibility and omit removed legacy interfaces. */
    }

    requirement def <'POSIX-2024-REM-001-55'> RemovedIssue7InterfacesLeaf55 {
        @NormativeRef {
            'standard' = "IEEE Std 1003.1-2024";
            volume = "XSH";
            clause = "Sec. 1.7";
            normType = "shall";
        }
        doc /* Header `stdalign.h` shall enforce POSIX.1-2024 feature-test macro visibility and omit removed legacy interfaces. */
    }

    requirement def <'POSIX-2024-REM-001-56'> RemovedIssue7InterfacesLeaf56 {
        @NormativeRef {
            'standard' = "IEEE Std 1003.1-2024";
            volume = "XSH";
            clause = "Sec. 1.7";
            normType = "shall";
        }
        doc /* Header `stdatomic.h` shall enforce POSIX.1-2024 feature-test macro visibility and omit removed legacy interfaces. */
    }

    requirement def <'POSIX-2024-REM-001-57'> RemovedIssue7InterfacesLeaf57 {
        @NormativeRef {
            'standard' = "IEEE Std 1003.1-2024";
            volume = "XSH";
            clause = "Sec. 1.7";
            normType = "shall";
        }
        doc /* Header `stdio.h` shall enforce POSIX.1-2024 feature-test macro visibility and omit removed legacy interfaces. */
    }

    requirement def <'POSIX-2024-REM-001-58'> RemovedIssue7InterfacesLeaf58 {
        @NormativeRef {
            'standard' = "IEEE Std 1003.1-2024";
            volume = "XSH";
            clause = "Sec. 1.7";
            normType = "shall";
        }
        doc /* Header `stdlib.h` shall enforce POSIX.1-2024 feature-test macro visibility and omit removed legacy interfaces. */
    }

    requirement def <'POSIX-2024-REM-001-59'> RemovedIssue7InterfacesLeaf59 {
        @NormativeRef {
            'standard' = "IEEE Std 1003.1-2024";
            volume = "XSH";
            clause = "Sec. 1.7";
            normType = "shall";
        }
        doc /* Header `stdnoreturn.h` shall enforce POSIX.1-2024 feature-test macro visibility and omit removed legacy interfaces. */
    }

    requirement def <'POSIX-2024-REM-001-60'> RemovedIssue7InterfacesLeaf60 {
        @NormativeRef {
            'standard' = "IEEE Std 1003.1-2024";
            volume = "XSH";
            clause = "Sec. 1.7";
            normType = "shall";
        }
        doc /* Header `string.h` shall enforce POSIX.1-2024 feature-test macro visibility and omit removed legacy interfaces. */
    }

    requirement def <'POSIX-2024-REM-001-61'> RemovedIssue7InterfacesLeaf61 {
        @NormativeRef {
            'standard' = "IEEE Std 1003.1-2024";
            volume = "XSH";
            clause = "Sec. 1.7";
            normType = "shall";
        }
        doc /* Header `strings.h` shall enforce POSIX.1-2024 feature-test macro visibility and omit removed legacy interfaces. */
    }

    requirement def <'POSIX-2024-REM-001-62'> RemovedIssue7InterfacesLeaf62 {
        @NormativeRef {
            'standard' = "IEEE Std 1003.1-2024";
            volume = "XSH";
            clause = "Sec. 1.7";
            normType = "shall";
        }
        doc /* Header `sys/ioctl.h` shall enforce POSIX.1-2024 feature-test macro visibility and omit removed legacy interfaces. */
    }

    requirement def <'POSIX-2024-REM-001-63'> RemovedIssue7InterfacesLeaf63 {
        @NormativeRef {
            'standard' = "IEEE Std 1003.1-2024";
            volume = "XSH";
            clause = "Sec. 1.7";
            normType = "shall";
        }
        doc /* Header `sys/ipc.h` shall enforce POSIX.1-2024 feature-test macro visibility and omit removed legacy interfaces. */
    }

    requirement def <'POSIX-2024-REM-001-64'> RemovedIssue7InterfacesLeaf64 {
        @NormativeRef {
            'standard' = "IEEE Std 1003.1-2024";
            volume = "XSH";
            clause = "Sec. 1.7";
            normType = "shall";
        }
        doc /* Header `sys/mman.h` shall enforce POSIX.1-2024 feature-test macro visibility and omit removed legacy interfaces. */
    }

    requirement def <'POSIX-2024-REM-001-65'> RemovedIssue7InterfacesLeaf65 {
        @NormativeRef {
            'standard' = "IEEE Std 1003.1-2024";
            volume = "XSH";
            clause = "Sec. 1.7";
            normType = "shall";
        }
        doc /* Header `sys/msg.h` shall enforce POSIX.1-2024 feature-test macro visibility and omit removed legacy interfaces. */
    }

    requirement def <'POSIX-2024-REM-001-66'> RemovedIssue7InterfacesLeaf66 {
        @NormativeRef {
            'standard' = "IEEE Std 1003.1-2024";
            volume = "XSH";
            clause = "Sec. 1.7";
            normType = "shall";
        }
        doc /* Header `sys/param.h` shall enforce POSIX.1-2024 feature-test macro visibility and omit removed legacy interfaces. */
    }

    requirement def <'POSIX-2024-REM-001-67'> RemovedIssue7InterfacesLeaf67 {
        @NormativeRef {
            'standard' = "IEEE Std 1003.1-2024";
            volume = "XSH";
            clause = "Sec. 1.7";
            normType = "shall";
        }
        doc /* Header `sys/poll.h` shall enforce POSIX.1-2024 feature-test macro visibility and omit removed legacy interfaces. */
    }

    requirement def <'POSIX-2024-REM-001-68'> RemovedIssue7InterfacesLeaf68 {
        @NormativeRef {
            'standard' = "IEEE Std 1003.1-2024";
            volume = "XSH";
            clause = "Sec. 1.7";
            normType = "shall";
        }
        doc /* Header `sys/resource.h` shall enforce POSIX.1-2024 feature-test macro visibility and omit removed legacy interfaces. */
    }

    requirement def <'POSIX-2024-REM-001-69'> RemovedIssue7InterfacesLeaf69 {
        @NormativeRef {
            'standard' = "IEEE Std 1003.1-2024";
            volume = "XSH";
            clause = "Sec. 1.7";
            normType = "shall";
        }
        doc /* Header `sys/select.h` shall enforce POSIX.1-2024 feature-test macro visibility and omit removed legacy interfaces. */
    }

    requirement def <'POSIX-2024-REM-001-70'> RemovedIssue7InterfacesLeaf70 {
        @NormativeRef {
            'standard' = "IEEE Std 1003.1-2024";
            volume = "XSH";
            clause = "Sec. 1.7";
            normType = "shall";
        }
        doc /* Header `sys/sem.h` shall enforce POSIX.1-2024 feature-test macro visibility and omit removed legacy interfaces. */
    }

    requirement def <'POSIX-2024-REM-001-71'> RemovedIssue7InterfacesLeaf71 {
        @NormativeRef {
            'standard' = "IEEE Std 1003.1-2024";
            volume = "XSH";
            clause = "Sec. 1.7";
            normType = "shall";
        }
        doc /* Header `sys/shm.h` shall enforce POSIX.1-2024 feature-test macro visibility and omit removed legacy interfaces. */
    }

    requirement def <'POSIX-2024-REM-001-72'> RemovedIssue7InterfacesLeaf72 {
        @NormativeRef {
            'standard' = "IEEE Std 1003.1-2024";
            volume = "XSH";
            clause = "Sec. 1.7";
            normType = "shall";
        }
        doc /* Header `sys/socket.h` shall enforce POSIX.1-2024 feature-test macro visibility and omit removed legacy interfaces. */
    }

    requirement def <'POSIX-2024-REM-001-73'> RemovedIssue7InterfacesLeaf73 {
        @NormativeRef {
            'standard' = "IEEE Std 1003.1-2024";
            volume = "XSH";
            clause = "Sec. 1.7";
            normType = "shall";
        }
        doc /* Header `sys/stat.h` shall enforce POSIX.1-2024 feature-test macro visibility and omit removed legacy interfaces. */
    }

    requirement def <'POSIX-2024-REM-001-74'> RemovedIssue7InterfacesLeaf74 {
        @NormativeRef {
            'standard' = "IEEE Std 1003.1-2024";
            volume = "XSH";
            clause = "Sec. 1.7";
            normType = "shall";
        }
        doc /* Header `sys/statfs.h` shall enforce POSIX.1-2024 feature-test macro visibility and omit removed legacy interfaces. */
    }

    requirement def <'POSIX-2024-REM-001-75'> RemovedIssue7InterfacesLeaf75 {
        @NormativeRef {
            'standard' = "IEEE Std 1003.1-2024";
            volume = "XSH";
            clause = "Sec. 1.7";
            normType = "shall";
        }
        doc /* Header `sys/statvfs.h` shall enforce POSIX.1-2024 feature-test macro visibility and omit removed legacy interfaces. */
    }

    requirement def <'POSIX-2024-REM-001-76'> RemovedIssue7InterfacesLeaf76 {
        @NormativeRef {
            'standard' = "IEEE Std 1003.1-2024";
            volume = "XSH";
            clause = "Sec. 1.7";
            normType = "shall";
        }
        doc /* Header `sys/syscall.h` shall enforce POSIX.1-2024 feature-test macro visibility and omit removed legacy interfaces. */
    }

    requirement def <'POSIX-2024-REM-001-77'> RemovedIssue7InterfacesLeaf77 {
        @NormativeRef {
            'standard' = "IEEE Std 1003.1-2024";
            volume = "XSH";
            clause = "Sec. 1.7";
            normType = "shall";
        }
        doc /* Header `sys/sysinfo.h` shall enforce POSIX.1-2024 feature-test macro visibility and omit removed legacy interfaces. */
    }

    requirement def <'POSIX-2024-REM-001-78'> RemovedIssue7InterfacesLeaf78 {
        @NormativeRef {
            'standard' = "IEEE Std 1003.1-2024";
            volume = "XSH";
            clause = "Sec. 1.7";
            normType = "shall";
        }
        doc /* Header `sys/sysmacros.h` shall enforce POSIX.1-2024 feature-test macro visibility and omit removed legacy interfaces. */
    }

    requirement def <'POSIX-2024-REM-001-79'> RemovedIssue7InterfacesLeaf79 {
        @NormativeRef {
            'standard' = "IEEE Std 1003.1-2024";
            volume = "XSH";
            clause = "Sec. 1.7";
            normType = "shall";
        }
        doc /* Header `sys/time.h` shall enforce POSIX.1-2024 feature-test macro visibility and omit removed legacy interfaces. */
    }

    requirement def <'POSIX-2024-REM-001-80'> RemovedIssue7InterfacesLeaf80 {
        @NormativeRef {
            'standard' = "IEEE Std 1003.1-2024";
            volume = "XSH";
            clause = "Sec. 1.7";
            normType = "shall";
        }
        doc /* Header `sys/times.h` shall enforce POSIX.1-2024 feature-test macro visibility and omit removed legacy interfaces. */
    }

    requirement def <'POSIX-2024-REM-001-81'> RemovedIssue7InterfacesLeaf81 {
        @NormativeRef {
            'standard' = "IEEE Std 1003.1-2024";
            volume = "XSH";
            clause = "Sec. 1.7";
            normType = "shall";
        }
        doc /* Header `sys/ttydefaults.h` shall enforce POSIX.1-2024 feature-test macro visibility and omit removed legacy interfaces. */
    }

    requirement def <'POSIX-2024-REM-001-82'> RemovedIssue7InterfacesLeaf82 {
        @NormativeRef {
            'standard' = "IEEE Std 1003.1-2024";
            volume = "XSH";
            clause = "Sec. 1.7";
            normType = "shall";
        }
        doc /* Header `sys/types.h` shall enforce POSIX.1-2024 feature-test macro visibility and omit removed legacy interfaces. */
    }

    requirement def <'POSIX-2024-REM-001-83'> RemovedIssue7InterfacesLeaf83 {
        @NormativeRef {
            'standard' = "IEEE Std 1003.1-2024";
            volume = "XSH";
            clause = "Sec. 1.7";
            normType = "shall";
        }
        doc /* Header `sys/uio.h` shall enforce POSIX.1-2024 feature-test macro visibility and omit removed legacy interfaces. */
    }

    requirement def <'POSIX-2024-REM-001-84'> RemovedIssue7InterfacesLeaf84 {
        @NormativeRef {
            'standard' = "IEEE Std 1003.1-2024";
            volume = "XSH";
            clause = "Sec. 1.7";
            normType = "shall";
        }
        doc /* Header `sys/un.h` shall enforce POSIX.1-2024 feature-test macro visibility and omit removed legacy interfaces. */
    }

    requirement def <'POSIX-2024-REM-001-85'> RemovedIssue7InterfacesLeaf85 {
        @NormativeRef {
            'standard' = "IEEE Std 1003.1-2024";
            volume = "XSH";
            clause = "Sec. 1.7";
            normType = "shall";
        }
        doc /* Header `sys/utsname.h` shall enforce POSIX.1-2024 feature-test macro visibility and omit removed legacy interfaces. */
    }

    requirement def <'POSIX-2024-REM-001-86'> RemovedIssue7InterfacesLeaf86 {
        @NormativeRef {
            'standard' = "IEEE Std 1003.1-2024";
            volume = "XSH";
            clause = "Sec. 1.7";
            normType = "shall";
        }
        doc /* Header `sys/vfs.h` shall enforce POSIX.1-2024 feature-test macro visibility and omit removed legacy interfaces. */
    }

    requirement def <'POSIX-2024-REM-001-87'> RemovedIssue7InterfacesLeaf87 {
        @NormativeRef {
            'standard' = "IEEE Std 1003.1-2024";
            volume = "XSH";
            clause = "Sec. 1.7";
            normType = "shall";
        }
        doc /* Header `sys/wait.h` shall enforce POSIX.1-2024 feature-test macro visibility and omit removed legacy interfaces. */
    }

    requirement def <'POSIX-2024-REM-001-88'> RemovedIssue7InterfacesLeaf88 {
        @NormativeRef {
            'standard' = "IEEE Std 1003.1-2024";
            volume = "XSH";
            clause = "Sec. 1.7";
            normType = "shall";
        }
        doc /* Header `syslog.h` shall enforce POSIX.1-2024 feature-test macro visibility and omit removed legacy interfaces. */
    }

    requirement def <'POSIX-2024-REM-001-89'> RemovedIssue7InterfacesLeaf89 {
        @NormativeRef {
            'standard' = "IEEE Std 1003.1-2024";
            volume = "XSH";
            clause = "Sec. 1.7";
            normType = "shall";
        }
        doc /* Header `tar.h` shall enforce POSIX.1-2024 feature-test macro visibility and omit removed legacy interfaces. */
    }

    requirement def <'POSIX-2024-REM-001-90'> RemovedIssue7InterfacesLeaf90 {
        @NormativeRef {
            'standard' = "IEEE Std 1003.1-2024";
            volume = "XSH";
            clause = "Sec. 1.7";
            normType = "shall";
        }
        doc /* Header `termios.h` shall enforce POSIX.1-2024 feature-test macro visibility and omit removed legacy interfaces. */
    }

    requirement def <'POSIX-2024-REM-001-91'> RemovedIssue7InterfacesLeaf91 {
        @NormativeRef {
            'standard' = "IEEE Std 1003.1-2024";
            volume = "XSH";
            clause = "Sec. 1.7";
            normType = "shall";
        }
        doc /* Header `tgmath.h` shall enforce POSIX.1-2024 feature-test macro visibility and omit removed legacy interfaces. */
    }

    requirement def <'POSIX-2024-REM-001-92'> RemovedIssue7InterfacesLeaf92 {
        @NormativeRef {
            'standard' = "IEEE Std 1003.1-2024";
            volume = "XSH";
            clause = "Sec. 1.7";
            normType = "shall";
        }
        doc /* Header `threads.h` shall enforce POSIX.1-2024 feature-test macro visibility and omit removed legacy interfaces. */
    }

    requirement def <'POSIX-2024-REM-001-93'> RemovedIssue7InterfacesLeaf93 {
        @NormativeRef {
            'standard' = "IEEE Std 1003.1-2024";
            volume = "XSH";
            clause = "Sec. 1.7";
            normType = "shall";
        }
        doc /* Header `time.h` shall enforce POSIX.1-2024 feature-test macro visibility and omit removed legacy interfaces. */
    }

    requirement def <'POSIX-2024-REM-001-94'> RemovedIssue7InterfacesLeaf94 {
        @NormativeRef {
            'standard' = "IEEE Std 1003.1-2024";
            volume = "XSH";
            clause = "Sec. 1.7";
            normType = "shall";
        }
        doc /* Header `uchar.h` shall enforce POSIX.1-2024 feature-test macro visibility and omit removed legacy interfaces. */
    }

    requirement def <'POSIX-2024-REM-001-95'> RemovedIssue7InterfacesLeaf95 {
        @NormativeRef {
            'standard' = "IEEE Std 1003.1-2024";
            volume = "XSH";
            clause = "Sec. 1.7";
            normType = "shall";
        }
        doc /* Header `unistd.h` shall enforce POSIX.1-2024 feature-test macro visibility and omit removed legacy interfaces. */
    }

    requirement def <'POSIX-2024-REM-001-96'> RemovedIssue7InterfacesLeaf96 {
        @NormativeRef {
            'standard' = "IEEE Std 1003.1-2024";
            volume = "XSH";
            clause = "Sec. 1.7";
            normType = "shall";
        }
        doc /* Header `utime.h` shall enforce POSIX.1-2024 feature-test macro visibility and omit removed legacy interfaces. */
    }

    requirement def <'POSIX-2024-REM-001-97'> RemovedIssue7InterfacesLeaf97 {
        @NormativeRef {
            'standard' = "IEEE Std 1003.1-2024";
            volume = "XSH";
            clause = "Sec. 1.7";
            normType = "shall";
        }
        doc /* Header `utmpx.h` shall enforce POSIX.1-2024 feature-test macro visibility and omit removed legacy interfaces. */
    }

    requirement def <'POSIX-2024-REM-001-98'> RemovedIssue7InterfacesLeaf98 {
        @NormativeRef {
            'standard' = "IEEE Std 1003.1-2024";
            volume = "XSH";
            clause = "Sec. 1.7";
            normType = "shall";
        }
        doc /* Header `wchar.h` shall enforce POSIX.1-2024 feature-test macro visibility and omit removed legacy interfaces. */
    }

    requirement def <'POSIX-2024-REM-001-99'> RemovedIssue7InterfacesLeaf99 {
        @NormativeRef {
            'standard' = "IEEE Std 1003.1-2024";
            volume = "XSH";
            clause = "Sec. 1.7";
            normType = "shall";
        }
        doc /* Header `wctype.h` shall enforce POSIX.1-2024 feature-test macro visibility and omit removed legacy interfaces. */
    }

    requirement def <'POSIX-2024-REM-001-100'> RemovedIssue7InterfacesLeaf100 {
        @NormativeRef {
            'standard' = "IEEE Std 1003.1-2024";
            volume = "XSH";
            clause = "Sec. 1.7";
            normType = "shall";
        }
        doc /* Header `wordexp.h` shall enforce POSIX.1-2024 feature-test macro visibility and omit removed legacy interfaces. */
    }

    requirement def <'POSIX-2024-C17-001-01'> IsoC17HeadersLeaf01 {
        @NormativeRef {
            'standard' = "ISO/IEC 9899:2018";
            volume = "C17";
            clause = "Sec. 7.15 / 7.17 / 7.23 / 7.26 / 7.28";
            normType = "shall";
        }
        doc /* Header `aio.h` shall declare ISO C17 and POSIX.1-2024 types, constants, and prototypes without host STL. */
    }

    requirement def <'POSIX-2024-C17-001-02'> IsoC17HeadersLeaf02 {
        @NormativeRef {
            'standard' = "ISO/IEC 9899:2018";
            volume = "C17";
            clause = "Sec. 7.15 / 7.17 / 7.23 / 7.26 / 7.28";
            normType = "shall";
        }
        doc /* Header `alloca.h` shall declare ISO C17 and POSIX.1-2024 types, constants, and prototypes without host STL. */
    }

    requirement def <'POSIX-2024-C17-001-03'> IsoC17HeadersLeaf03 {
        @NormativeRef {
            'standard' = "ISO/IEC 9899:2018";
            volume = "C17";
            clause = "Sec. 7.15 / 7.17 / 7.23 / 7.26 / 7.28";
            normType = "shall";
        }
        doc /* Header `arpa/inet.h` shall declare ISO C17 and POSIX.1-2024 types, constants, and prototypes without host STL. */
    }

    requirement def <'POSIX-2024-C17-001-04'> IsoC17HeadersLeaf04 {
        @NormativeRef {
            'standard' = "ISO/IEC 9899:2018";
            volume = "C17";
            clause = "Sec. 7.15 / 7.17 / 7.23 / 7.26 / 7.28";
            normType = "shall";
        }
        doc /* Header `assert.h` shall declare ISO C17 and POSIX.1-2024 types, constants, and prototypes without host STL. */
    }

    requirement def <'POSIX-2024-C17-001-05'> IsoC17HeadersLeaf05 {
        @NormativeRef {
            'standard' = "ISO/IEC 9899:2018";
            volume = "C17";
            clause = "Sec. 7.15 / 7.17 / 7.23 / 7.26 / 7.28";
            normType = "shall";
        }
        doc /* Header `byteswap.h` shall declare ISO C17 and POSIX.1-2024 types, constants, and prototypes without host STL. */
    }

    requirement def <'POSIX-2024-C17-001-06'> IsoC17HeadersLeaf06 {
        @NormativeRef {
            'standard' = "ISO/IEC 9899:2018";
            volume = "C17";
            clause = "Sec. 7.15 / 7.17 / 7.23 / 7.26 / 7.28";
            normType = "shall";
        }
        doc /* Header `complex.h` shall declare ISO C17 and POSIX.1-2024 types, constants, and prototypes without host STL. */
    }

    requirement def <'POSIX-2024-C17-001-07'> IsoC17HeadersLeaf07 {
        @NormativeRef {
            'standard' = "ISO/IEC 9899:2018";
            volume = "C17";
            clause = "Sec. 7.15 / 7.17 / 7.23 / 7.26 / 7.28";
            normType = "shall";
        }
        doc /* Header `cpio.h` shall declare ISO C17 and POSIX.1-2024 types, constants, and prototypes without host STL. */
    }

    requirement def <'POSIX-2024-C17-001-08'> IsoC17HeadersLeaf08 {
        @NormativeRef {
            'standard' = "ISO/IEC 9899:2018";
            volume = "C17";
            clause = "Sec. 7.15 / 7.17 / 7.23 / 7.26 / 7.28";
            normType = "shall";
        }
        doc /* Header `ctype.h` shall declare ISO C17 and POSIX.1-2024 types, constants, and prototypes without host STL. */
    }

    requirement def <'POSIX-2024-C17-001-09'> IsoC17HeadersLeaf09 {
        @NormativeRef {
            'standard' = "ISO/IEC 9899:2018";
            volume = "C17";
            clause = "Sec. 7.15 / 7.17 / 7.23 / 7.26 / 7.28";
            normType = "shall";
        }
        doc /* Header `devctl.h` shall declare ISO C17 and POSIX.1-2024 types, constants, and prototypes without host STL. */
    }

    requirement def <'POSIX-2024-C17-001-10'> IsoC17HeadersLeaf10 {
        @NormativeRef {
            'standard' = "ISO/IEC 9899:2018";
            volume = "C17";
            clause = "Sec. 7.15 / 7.17 / 7.23 / 7.26 / 7.28";
            normType = "shall";
        }
        doc /* Header `dirent.h` shall declare ISO C17 and POSIX.1-2024 types, constants, and prototypes without host STL. */
    }

    requirement def <'POSIX-2024-C17-001-11'> IsoC17HeadersLeaf11 {
        @NormativeRef {
            'standard' = "ISO/IEC 9899:2018";
            volume = "C17";
            clause = "Sec. 7.15 / 7.17 / 7.23 / 7.26 / 7.28";
            normType = "shall";
        }
        doc /* Header `dlfcn.h` shall declare ISO C17 and POSIX.1-2024 types, constants, and prototypes without host STL. */
    }

    requirement def <'POSIX-2024-C17-001-12'> IsoC17HeadersLeaf12 {
        @NormativeRef {
            'standard' = "ISO/IEC 9899:2018";
            volume = "C17";
            clause = "Sec. 7.15 / 7.17 / 7.23 / 7.26 / 7.28";
            normType = "shall";
        }
        doc /* Header `endian.h` shall declare ISO C17 and POSIX.1-2024 types, constants, and prototypes without host STL. */
    }

    requirement def <'POSIX-2024-C17-001-13'> IsoC17HeadersLeaf13 {
        @NormativeRef {
            'standard' = "ISO/IEC 9899:2018";
            volume = "C17";
            clause = "Sec. 7.15 / 7.17 / 7.23 / 7.26 / 7.28";
            normType = "shall";
        }
        doc /* Header `errno.h` shall declare ISO C17 and POSIX.1-2024 types, constants, and prototypes without host STL. */
    }

    requirement def <'POSIX-2024-C17-001-14'> IsoC17HeadersLeaf14 {
        @NormativeRef {
            'standard' = "ISO/IEC 9899:2018";
            volume = "C17";
            clause = "Sec. 7.15 / 7.17 / 7.23 / 7.26 / 7.28";
            normType = "shall";
        }
        doc /* Header `fcntl.h` shall declare ISO C17 and POSIX.1-2024 types, constants, and prototypes without host STL. */
    }

    requirement def <'POSIX-2024-C17-001-15'> IsoC17HeadersLeaf15 {
        @NormativeRef {
            'standard' = "ISO/IEC 9899:2018";
            volume = "C17";
            clause = "Sec. 7.15 / 7.17 / 7.23 / 7.26 / 7.28";
            normType = "shall";
        }
        doc /* Header `features.h` shall declare ISO C17 and POSIX.1-2024 types, constants, and prototypes without host STL. */
    }

    requirement def <'POSIX-2024-C17-001-16'> IsoC17HeadersLeaf16 {
        @NormativeRef {
            'standard' = "ISO/IEC 9899:2018";
            volume = "C17";
            clause = "Sec. 7.15 / 7.17 / 7.23 / 7.26 / 7.28";
            normType = "shall";
        }
        doc /* Header `fenv.h` shall declare ISO C17 and POSIX.1-2024 types, constants, and prototypes without host STL. */
    }

    requirement def <'POSIX-2024-C17-001-17'> IsoC17HeadersLeaf17 {
        @NormativeRef {
            'standard' = "ISO/IEC 9899:2018";
            volume = "C17";
            clause = "Sec. 7.15 / 7.17 / 7.23 / 7.26 / 7.28";
            normType = "shall";
        }
        doc /* Header `fmtmsg.h` shall declare ISO C17 and POSIX.1-2024 types, constants, and prototypes without host STL. */
    }

    requirement def <'POSIX-2024-C17-001-18'> IsoC17HeadersLeaf18 {
        @NormativeRef {
            'standard' = "ISO/IEC 9899:2018";
            volume = "C17";
            clause = "Sec. 7.15 / 7.17 / 7.23 / 7.26 / 7.28";
            normType = "shall";
        }
        doc /* Header `fnmatch.h` shall declare ISO C17 and POSIX.1-2024 types, constants, and prototypes without host STL. */
    }

    requirement def <'POSIX-2024-C17-001-19'> IsoC17HeadersLeaf19 {
        @NormativeRef {
            'standard' = "ISO/IEC 9899:2018";
            volume = "C17";
            clause = "Sec. 7.15 / 7.17 / 7.23 / 7.26 / 7.28";
            normType = "shall";
        }
        doc /* Header `ftw.h` shall declare ISO C17 and POSIX.1-2024 types, constants, and prototypes without host STL. */
    }

    requirement def <'POSIX-2024-C17-001-20'> IsoC17HeadersLeaf20 {
        @NormativeRef {
            'standard' = "ISO/IEC 9899:2018";
            volume = "C17";
            clause = "Sec. 7.15 / 7.17 / 7.23 / 7.26 / 7.28";
            normType = "shall";
        }
        doc /* Header `getopt.h` shall declare ISO C17 and POSIX.1-2024 types, constants, and prototypes without host STL. */
    }

    requirement def <'POSIX-2024-C17-001-21'> IsoC17HeadersLeaf21 {
        @NormativeRef {
            'standard' = "ISO/IEC 9899:2018";
            volume = "C17";
            clause = "Sec. 7.15 / 7.17 / 7.23 / 7.26 / 7.28";
            normType = "shall";
        }
        doc /* Header `glob.h` shall declare ISO C17 and POSIX.1-2024 types, constants, and prototypes without host STL. */
    }

    requirement def <'POSIX-2024-C17-001-22'> IsoC17HeadersLeaf22 {
        @NormativeRef {
            'standard' = "ISO/IEC 9899:2018";
            volume = "C17";
            clause = "Sec. 7.15 / 7.17 / 7.23 / 7.26 / 7.28";
            normType = "shall";
        }
        doc /* Header `grp.h` shall declare ISO C17 and POSIX.1-2024 types, constants, and prototypes without host STL. */
    }

    requirement def <'POSIX-2024-C17-001-23'> IsoC17HeadersLeaf23 {
        @NormativeRef {
            'standard' = "ISO/IEC 9899:2018";
            volume = "C17";
            clause = "Sec. 7.15 / 7.17 / 7.23 / 7.26 / 7.28";
            normType = "shall";
        }
        doc /* Header `iconv.h` shall declare ISO C17 and POSIX.1-2024 types, constants, and prototypes without host STL. */
    }

    requirement def <'POSIX-2024-C17-001-24'> IsoC17HeadersLeaf24 {
        @NormativeRef {
            'standard' = "ISO/IEC 9899:2018";
            volume = "C17";
            clause = "Sec. 7.15 / 7.17 / 7.23 / 7.26 / 7.28";
            normType = "shall";
        }
        doc /* Header `inttypes.h` shall declare ISO C17 and POSIX.1-2024 types, constants, and prototypes without host STL. */
    }

    requirement def <'POSIX-2024-C17-001-25'> IsoC17HeadersLeaf25 {
        @NormativeRef {
            'standard' = "ISO/IEC 9899:2018";
            volume = "C17";
            clause = "Sec. 7.15 / 7.17 / 7.23 / 7.26 / 7.28";
            normType = "shall";
        }
        doc /* Header `langinfo.h` shall declare ISO C17 and POSIX.1-2024 types, constants, and prototypes without host STL. */
    }

    requirement def <'POSIX-2024-C17-001-26'> IsoC17HeadersLeaf26 {
        @NormativeRef {
            'standard' = "ISO/IEC 9899:2018";
            volume = "C17";
            clause = "Sec. 7.15 / 7.17 / 7.23 / 7.26 / 7.28";
            normType = "shall";
        }
        doc /* Header `libgen.h` shall declare ISO C17 and POSIX.1-2024 types, constants, and prototypes without host STL. */
    }

    requirement def <'POSIX-2024-C17-001-27'> IsoC17HeadersLeaf27 {
        @NormativeRef {
            'standard' = "ISO/IEC 9899:2018";
            volume = "C17";
            clause = "Sec. 7.15 / 7.17 / 7.23 / 7.26 / 7.28";
            normType = "shall";
        }
        doc /* Header `libintl.h` shall declare ISO C17 and POSIX.1-2024 types, constants, and prototypes without host STL. */
    }

    requirement def <'POSIX-2024-C17-001-28'> IsoC17HeadersLeaf28 {
        @NormativeRef {
            'standard' = "ISO/IEC 9899:2018";
            volume = "C17";
            clause = "Sec. 7.15 / 7.17 / 7.23 / 7.26 / 7.28";
            normType = "shall";
        }
        doc /* Header `limits.h` shall declare ISO C17 and POSIX.1-2024 types, constants, and prototypes without host STL. */
    }

    requirement def <'POSIX-2024-C17-001-29'> IsoC17HeadersLeaf29 {
        @NormativeRef {
            'standard' = "ISO/IEC 9899:2018";
            volume = "C17";
            clause = "Sec. 7.15 / 7.17 / 7.23 / 7.26 / 7.28";
            normType = "shall";
        }
        doc /* Header `locale.h` shall declare ISO C17 and POSIX.1-2024 types, constants, and prototypes without host STL. */
    }

    requirement def <'POSIX-2024-C17-001-30'> IsoC17HeadersLeaf30 {
        @NormativeRef {
            'standard' = "ISO/IEC 9899:2018";
            volume = "C17";
            clause = "Sec. 7.15 / 7.17 / 7.23 / 7.26 / 7.28";
            normType = "shall";
        }
        doc /* Header `malloc.h` shall declare ISO C17 and POSIX.1-2024 types, constants, and prototypes without host STL. */
    }

    requirement def <'POSIX-2024-C17-001-31'> IsoC17HeadersLeaf31 {
        @NormativeRef {
            'standard' = "ISO/IEC 9899:2018";
            volume = "C17";
            clause = "Sec. 7.15 / 7.17 / 7.23 / 7.26 / 7.28";
            normType = "shall";
        }
        doc /* Header `math.h` shall declare ISO C17 and POSIX.1-2024 types, constants, and prototypes without host STL. */
    }

    requirement def <'POSIX-2024-C17-001-32'> IsoC17HeadersLeaf32 {
        @NormativeRef {
            'standard' = "ISO/IEC 9899:2018";
            volume = "C17";
            clause = "Sec. 7.15 / 7.17 / 7.23 / 7.26 / 7.28";
            normType = "shall";
        }
        doc /* Header `mntent.h` shall declare ISO C17 and POSIX.1-2024 types, constants, and prototypes without host STL. */
    }

    requirement def <'POSIX-2024-C17-001-33'> IsoC17HeadersLeaf33 {
        @NormativeRef {
            'standard' = "ISO/IEC 9899:2018";
            volume = "C17";
            clause = "Sec. 7.15 / 7.17 / 7.23 / 7.26 / 7.28";
            normType = "shall";
        }
        doc /* Header `monetary.h` shall declare ISO C17 and POSIX.1-2024 types, constants, and prototypes without host STL. */
    }

    requirement def <'POSIX-2024-C17-001-34'> IsoC17HeadersLeaf34 {
        @NormativeRef {
            'standard' = "ISO/IEC 9899:2018";
            volume = "C17";
            clause = "Sec. 7.15 / 7.17 / 7.23 / 7.26 / 7.28";
            normType = "shall";
        }
        doc /* Header `mqueue.h` shall declare ISO C17 and POSIX.1-2024 types, constants, and prototypes without host STL. */
    }

    requirement def <'POSIX-2024-C17-001-35'> IsoC17HeadersLeaf35 {
        @NormativeRef {
            'standard' = "ISO/IEC 9899:2018";
            volume = "C17";
            clause = "Sec. 7.15 / 7.17 / 7.23 / 7.26 / 7.28";
            normType = "shall";
        }
        doc /* Header `net/if.h` shall declare ISO C17 and POSIX.1-2024 types, constants, and prototypes without host STL. */
    }

    requirement def <'POSIX-2024-C17-001-36'> IsoC17HeadersLeaf36 {
        @NormativeRef {
            'standard' = "ISO/IEC 9899:2018";
            volume = "C17";
            clause = "Sec. 7.15 / 7.17 / 7.23 / 7.26 / 7.28";
            normType = "shall";
        }
        doc /* Header `netdb.h` shall declare ISO C17 and POSIX.1-2024 types, constants, and prototypes without host STL. */
    }

    requirement def <'POSIX-2024-C17-001-37'> IsoC17HeadersLeaf37 {
        @NormativeRef {
            'standard' = "ISO/IEC 9899:2018";
            volume = "C17";
            clause = "Sec. 7.15 / 7.17 / 7.23 / 7.26 / 7.28";
            normType = "shall";
        }
        doc /* Header `netinet/in.h` shall declare ISO C17 and POSIX.1-2024 types, constants, and prototypes without host STL. */
    }

    requirement def <'POSIX-2024-C17-001-38'> IsoC17HeadersLeaf38 {
        @NormativeRef {
            'standard' = "ISO/IEC 9899:2018";
            volume = "C17";
            clause = "Sec. 7.15 / 7.17 / 7.23 / 7.26 / 7.28";
            normType = "shall";
        }
        doc /* Header `netinet/ip.h` shall declare ISO C17 and POSIX.1-2024 types, constants, and prototypes without host STL. */
    }

    requirement def <'POSIX-2024-C17-001-39'> IsoC17HeadersLeaf39 {
        @NormativeRef {
            'standard' = "ISO/IEC 9899:2018";
            volume = "C17";
            clause = "Sec. 7.15 / 7.17 / 7.23 / 7.26 / 7.28";
            normType = "shall";
        }
        doc /* Header `netinet/ip_icmp.h` shall declare ISO C17 and POSIX.1-2024 types, constants, and prototypes without host STL. */
    }

    requirement def <'POSIX-2024-C17-001-40'> IsoC17HeadersLeaf40 {
        @NormativeRef {
            'standard' = "ISO/IEC 9899:2018";
            volume = "C17";
            clause = "Sec. 7.15 / 7.17 / 7.23 / 7.26 / 7.28";
            normType = "shall";
        }
        doc /* Header `netinet/tcp.h` shall declare ISO C17 and POSIX.1-2024 types, constants, and prototypes without host STL. */
    }

    requirement def <'POSIX-2024-C17-001-41'> IsoC17HeadersLeaf41 {
        @NormativeRef {
            'standard' = "ISO/IEC 9899:2018";
            volume = "C17";
            clause = "Sec. 7.15 / 7.17 / 7.23 / 7.26 / 7.28";
            normType = "shall";
        }
        doc /* Header `nl_types.h` shall declare ISO C17 and POSIX.1-2024 types, constants, and prototypes without host STL. */
    }

    requirement def <'POSIX-2024-C17-001-42'> IsoC17HeadersLeaf42 {
        @NormativeRef {
            'standard' = "ISO/IEC 9899:2018";
            volume = "C17";
            clause = "Sec. 7.15 / 7.17 / 7.23 / 7.26 / 7.28";
            normType = "shall";
        }
        doc /* Header `paths.h` shall declare ISO C17 and POSIX.1-2024 types, constants, and prototypes without host STL. */
    }

    requirement def <'POSIX-2024-C17-001-43'> IsoC17HeadersLeaf43 {
        @NormativeRef {
            'standard' = "ISO/IEC 9899:2018";
            volume = "C17";
            clause = "Sec. 7.15 / 7.17 / 7.23 / 7.26 / 7.28";
            normType = "shall";
        }
        doc /* Header `poll.h` shall declare ISO C17 and POSIX.1-2024 types, constants, and prototypes without host STL. */
    }

    requirement def <'POSIX-2024-C17-001-44'> IsoC17HeadersLeaf44 {
        @NormativeRef {
            'standard' = "ISO/IEC 9899:2018";
            volume = "C17";
            clause = "Sec. 7.15 / 7.17 / 7.23 / 7.26 / 7.28";
            normType = "shall";
        }
        doc /* Header `pthread.h` shall declare ISO C17 and POSIX.1-2024 types, constants, and prototypes without host STL. */
    }

    requirement def <'POSIX-2024-C17-001-45'> IsoC17HeadersLeaf45 {
        @NormativeRef {
            'standard' = "ISO/IEC 9899:2018";
            volume = "C17";
            clause = "Sec. 7.15 / 7.17 / 7.23 / 7.26 / 7.28";
            normType = "shall";
        }
        doc /* Header `pty.h` shall declare ISO C17 and POSIX.1-2024 types, constants, and prototypes without host STL. */
    }

    requirement def <'POSIX-2024-C17-001-46'> IsoC17HeadersLeaf46 {
        @NormativeRef {
            'standard' = "ISO/IEC 9899:2018";
            volume = "C17";
            clause = "Sec. 7.15 / 7.17 / 7.23 / 7.26 / 7.28";
            normType = "shall";
        }
        doc /* Header `pwd.h` shall declare ISO C17 and POSIX.1-2024 types, constants, and prototypes without host STL. */
    }

    requirement def <'POSIX-2024-C17-001-47'> IsoC17HeadersLeaf47 {
        @NormativeRef {
            'standard' = "ISO/IEC 9899:2018";
            volume = "C17";
            clause = "Sec. 7.15 / 7.17 / 7.23 / 7.26 / 7.28";
            normType = "shall";
        }
        doc /* Header `regex.h` shall declare ISO C17 and POSIX.1-2024 types, constants, and prototypes without host STL. */
    }

    requirement def <'POSIX-2024-C17-001-48'> IsoC17HeadersLeaf48 {
        @NormativeRef {
            'standard' = "ISO/IEC 9899:2018";
            volume = "C17";
            clause = "Sec. 7.15 / 7.17 / 7.23 / 7.26 / 7.28";
            normType = "shall";
        }
        doc /* Header `resolv.h` shall declare ISO C17 and POSIX.1-2024 types, constants, and prototypes without host STL. */
    }

    requirement def <'POSIX-2024-C17-001-49'> IsoC17HeadersLeaf49 {
        @NormativeRef {
            'standard' = "ISO/IEC 9899:2018";
            volume = "C17";
            clause = "Sec. 7.15 / 7.17 / 7.23 / 7.26 / 7.28";
            normType = "shall";
        }
        doc /* Header `sched.h` shall declare ISO C17 and POSIX.1-2024 types, constants, and prototypes without host STL. */
    }

    requirement def <'POSIX-2024-C17-001-50'> IsoC17HeadersLeaf50 {
        @NormativeRef {
            'standard' = "ISO/IEC 9899:2018";
            volume = "C17";
            clause = "Sec. 7.15 / 7.17 / 7.23 / 7.26 / 7.28";
            normType = "shall";
        }
        doc /* Header `search.h` shall declare ISO C17 and POSIX.1-2024 types, constants, and prototypes without host STL. */
    }

    requirement def <'POSIX-2024-C17-001-51'> IsoC17HeadersLeaf51 {
        @NormativeRef {
            'standard' = "ISO/IEC 9899:2018";
            volume = "C17";
            clause = "Sec. 7.15 / 7.17 / 7.23 / 7.26 / 7.28";
            normType = "shall";
        }
        doc /* Header `semaphore.h` shall declare ISO C17 and POSIX.1-2024 types, constants, and prototypes without host STL. */
    }

    requirement def <'POSIX-2024-C17-001-52'> IsoC17HeadersLeaf52 {
        @NormativeRef {
            'standard' = "ISO/IEC 9899:2018";
            volume = "C17";
            clause = "Sec. 7.15 / 7.17 / 7.23 / 7.26 / 7.28";
            normType = "shall";
        }
        doc /* Header `setjmp.h` shall declare ISO C17 and POSIX.1-2024 types, constants, and prototypes without host STL. */
    }

    requirement def <'POSIX-2024-C17-001-53'> IsoC17HeadersLeaf53 {
        @NormativeRef {
            'standard' = "ISO/IEC 9899:2018";
            volume = "C17";
            clause = "Sec. 7.15 / 7.17 / 7.23 / 7.26 / 7.28";
            normType = "shall";
        }
        doc /* Header `signal.h` shall declare ISO C17 and POSIX.1-2024 types, constants, and prototypes without host STL. */
    }

    requirement def <'POSIX-2024-C17-001-54'> IsoC17HeadersLeaf54 {
        @NormativeRef {
            'standard' = "ISO/IEC 9899:2018";
            volume = "C17";
            clause = "Sec. 7.15 / 7.17 / 7.23 / 7.26 / 7.28";
            normType = "shall";
        }
        doc /* Header `spawn.h` shall declare ISO C17 and POSIX.1-2024 types, constants, and prototypes without host STL. */
    }

    requirement def <'POSIX-2024-C17-001-55'> IsoC17HeadersLeaf55 {
        @NormativeRef {
            'standard' = "ISO/IEC 9899:2018";
            volume = "C17";
            clause = "Sec. 7.15 / 7.17 / 7.23 / 7.26 / 7.28";
            normType = "shall";
        }
        doc /* Header `stdalign.h` shall declare ISO C17 and POSIX.1-2024 types, constants, and prototypes without host STL. */
    }

    requirement def <'POSIX-2024-C17-001-56'> IsoC17HeadersLeaf56 {
        @NormativeRef {
            'standard' = "ISO/IEC 9899:2018";
            volume = "C17";
            clause = "Sec. 7.15 / 7.17 / 7.23 / 7.26 / 7.28";
            normType = "shall";
        }
        doc /* Header `stdatomic.h` shall declare ISO C17 and POSIX.1-2024 types, constants, and prototypes without host STL. */
    }

    requirement def <'POSIX-2024-C17-001-57'> IsoC17HeadersLeaf57 {
        @NormativeRef {
            'standard' = "ISO/IEC 9899:2018";
            volume = "C17";
            clause = "Sec. 7.15 / 7.17 / 7.23 / 7.26 / 7.28";
            normType = "shall";
        }
        doc /* Header `stdio.h` shall declare ISO C17 and POSIX.1-2024 types, constants, and prototypes without host STL. */
    }

    requirement def <'POSIX-2024-C17-001-58'> IsoC17HeadersLeaf58 {
        @NormativeRef {
            'standard' = "ISO/IEC 9899:2018";
            volume = "C17";
            clause = "Sec. 7.15 / 7.17 / 7.23 / 7.26 / 7.28";
            normType = "shall";
        }
        doc /* Header `stdlib.h` shall declare ISO C17 and POSIX.1-2024 types, constants, and prototypes without host STL. */
    }

    requirement def <'POSIX-2024-C17-001-59'> IsoC17HeadersLeaf59 {
        @NormativeRef {
            'standard' = "ISO/IEC 9899:2018";
            volume = "C17";
            clause = "Sec. 7.15 / 7.17 / 7.23 / 7.26 / 7.28";
            normType = "shall";
        }
        doc /* Header `stdnoreturn.h` shall declare ISO C17 and POSIX.1-2024 types, constants, and prototypes without host STL. */
    }

    requirement def <'POSIX-2024-C17-001-60'> IsoC17HeadersLeaf60 {
        @NormativeRef {
            'standard' = "ISO/IEC 9899:2018";
            volume = "C17";
            clause = "Sec. 7.15 / 7.17 / 7.23 / 7.26 / 7.28";
            normType = "shall";
        }
        doc /* Header `string.h` shall declare ISO C17 and POSIX.1-2024 types, constants, and prototypes without host STL. */
    }

    requirement def <'POSIX-2024-C17-001-61'> IsoC17HeadersLeaf61 {
        @NormativeRef {
            'standard' = "ISO/IEC 9899:2018";
            volume = "C17";
            clause = "Sec. 7.15 / 7.17 / 7.23 / 7.26 / 7.28";
            normType = "shall";
        }
        doc /* Header `strings.h` shall declare ISO C17 and POSIX.1-2024 types, constants, and prototypes without host STL. */
    }

    requirement def <'POSIX-2024-C17-001-62'> IsoC17HeadersLeaf62 {
        @NormativeRef {
            'standard' = "ISO/IEC 9899:2018";
            volume = "C17";
            clause = "Sec. 7.15 / 7.17 / 7.23 / 7.26 / 7.28";
            normType = "shall";
        }
        doc /* Header `sys/ioctl.h` shall declare ISO C17 and POSIX.1-2024 types, constants, and prototypes without host STL. */
    }

    requirement def <'POSIX-2024-C17-001-63'> IsoC17HeadersLeaf63 {
        @NormativeRef {
            'standard' = "ISO/IEC 9899:2018";
            volume = "C17";
            clause = "Sec. 7.15 / 7.17 / 7.23 / 7.26 / 7.28";
            normType = "shall";
        }
        doc /* Header `sys/ipc.h` shall declare ISO C17 and POSIX.1-2024 types, constants, and prototypes without host STL. */
    }

    requirement def <'POSIX-2024-C17-001-64'> IsoC17HeadersLeaf64 {
        @NormativeRef {
            'standard' = "ISO/IEC 9899:2018";
            volume = "C17";
            clause = "Sec. 7.15 / 7.17 / 7.23 / 7.26 / 7.28";
            normType = "shall";
        }
        doc /* Header `sys/mman.h` shall declare ISO C17 and POSIX.1-2024 types, constants, and prototypes without host STL. */
    }

    requirement def <'POSIX-2024-C17-001-65'> IsoC17HeadersLeaf65 {
        @NormativeRef {
            'standard' = "ISO/IEC 9899:2018";
            volume = "C17";
            clause = "Sec. 7.15 / 7.17 / 7.23 / 7.26 / 7.28";
            normType = "shall";
        }
        doc /* Header `sys/msg.h` shall declare ISO C17 and POSIX.1-2024 types, constants, and prototypes without host STL. */
    }

    requirement def <'POSIX-2024-C17-001-66'> IsoC17HeadersLeaf66 {
        @NormativeRef {
            'standard' = "ISO/IEC 9899:2018";
            volume = "C17";
            clause = "Sec. 7.15 / 7.17 / 7.23 / 7.26 / 7.28";
            normType = "shall";
        }
        doc /* Header `sys/param.h` shall declare ISO C17 and POSIX.1-2024 types, constants, and prototypes without host STL. */
    }

    requirement def <'POSIX-2024-C17-001-67'> IsoC17HeadersLeaf67 {
        @NormativeRef {
            'standard' = "ISO/IEC 9899:2018";
            volume = "C17";
            clause = "Sec. 7.15 / 7.17 / 7.23 / 7.26 / 7.28";
            normType = "shall";
        }
        doc /* Header `sys/poll.h` shall declare ISO C17 and POSIX.1-2024 types, constants, and prototypes without host STL. */
    }

    requirement def <'POSIX-2024-C17-001-68'> IsoC17HeadersLeaf68 {
        @NormativeRef {
            'standard' = "ISO/IEC 9899:2018";
            volume = "C17";
            clause = "Sec. 7.15 / 7.17 / 7.23 / 7.26 / 7.28";
            normType = "shall";
        }
        doc /* Header `sys/resource.h` shall declare ISO C17 and POSIX.1-2024 types, constants, and prototypes without host STL. */
    }

    requirement def <'POSIX-2024-C17-001-69'> IsoC17HeadersLeaf69 {
        @NormativeRef {
            'standard' = "ISO/IEC 9899:2018";
            volume = "C17";
            clause = "Sec. 7.15 / 7.17 / 7.23 / 7.26 / 7.28";
            normType = "shall";
        }
        doc /* Header `sys/select.h` shall declare ISO C17 and POSIX.1-2024 types, constants, and prototypes without host STL. */
    }

    requirement def <'POSIX-2024-C17-001-70'> IsoC17HeadersLeaf70 {
        @NormativeRef {
            'standard' = "ISO/IEC 9899:2018";
            volume = "C17";
            clause = "Sec. 7.15 / 7.17 / 7.23 / 7.26 / 7.28";
            normType = "shall";
        }
        doc /* Header `sys/sem.h` shall declare ISO C17 and POSIX.1-2024 types, constants, and prototypes without host STL. */
    }

    requirement def <'POSIX-2024-C17-001-71'> IsoC17HeadersLeaf71 {
        @NormativeRef {
            'standard' = "ISO/IEC 9899:2018";
            volume = "C17";
            clause = "Sec. 7.15 / 7.17 / 7.23 / 7.26 / 7.28";
            normType = "shall";
        }
        doc /* Header `sys/shm.h` shall declare ISO C17 and POSIX.1-2024 types, constants, and prototypes without host STL. */
    }

    requirement def <'POSIX-2024-C17-001-72'> IsoC17HeadersLeaf72 {
        @NormativeRef {
            'standard' = "ISO/IEC 9899:2018";
            volume = "C17";
            clause = "Sec. 7.15 / 7.17 / 7.23 / 7.26 / 7.28";
            normType = "shall";
        }
        doc /* Header `sys/socket.h` shall declare ISO C17 and POSIX.1-2024 types, constants, and prototypes without host STL. */
    }

    requirement def <'POSIX-2024-C17-001-73'> IsoC17HeadersLeaf73 {
        @NormativeRef {
            'standard' = "ISO/IEC 9899:2018";
            volume = "C17";
            clause = "Sec. 7.15 / 7.17 / 7.23 / 7.26 / 7.28";
            normType = "shall";
        }
        doc /* Header `sys/stat.h` shall declare ISO C17 and POSIX.1-2024 types, constants, and prototypes without host STL. */
    }

    requirement def <'POSIX-2024-C17-001-74'> IsoC17HeadersLeaf74 {
        @NormativeRef {
            'standard' = "ISO/IEC 9899:2018";
            volume = "C17";
            clause = "Sec. 7.15 / 7.17 / 7.23 / 7.26 / 7.28";
            normType = "shall";
        }
        doc /* Header `sys/statfs.h` shall declare ISO C17 and POSIX.1-2024 types, constants, and prototypes without host STL. */
    }

    requirement def <'POSIX-2024-C17-001-75'> IsoC17HeadersLeaf75 {
        @NormativeRef {
            'standard' = "ISO/IEC 9899:2018";
            volume = "C17";
            clause = "Sec. 7.15 / 7.17 / 7.23 / 7.26 / 7.28";
            normType = "shall";
        }
        doc /* Header `sys/statvfs.h` shall declare ISO C17 and POSIX.1-2024 types, constants, and prototypes without host STL. */
    }

    requirement def <'POSIX-2024-C17-001-76'> IsoC17HeadersLeaf76 {
        @NormativeRef {
            'standard' = "ISO/IEC 9899:2018";
            volume = "C17";
            clause = "Sec. 7.15 / 7.17 / 7.23 / 7.26 / 7.28";
            normType = "shall";
        }
        doc /* Header `sys/syscall.h` shall declare ISO C17 and POSIX.1-2024 types, constants, and prototypes without host STL. */
    }

    requirement def <'POSIX-2024-C17-001-77'> IsoC17HeadersLeaf77 {
        @NormativeRef {
            'standard' = "ISO/IEC 9899:2018";
            volume = "C17";
            clause = "Sec. 7.15 / 7.17 / 7.23 / 7.26 / 7.28";
            normType = "shall";
        }
        doc /* Header `sys/sysinfo.h` shall declare ISO C17 and POSIX.1-2024 types, constants, and prototypes without host STL. */
    }

    requirement def <'POSIX-2024-C17-001-78'> IsoC17HeadersLeaf78 {
        @NormativeRef {
            'standard' = "ISO/IEC 9899:2018";
            volume = "C17";
            clause = "Sec. 7.15 / 7.17 / 7.23 / 7.26 / 7.28";
            normType = "shall";
        }
        doc /* Header `sys/sysmacros.h` shall declare ISO C17 and POSIX.1-2024 types, constants, and prototypes without host STL. */
    }

    requirement def <'POSIX-2024-C17-001-79'> IsoC17HeadersLeaf79 {
        @NormativeRef {
            'standard' = "ISO/IEC 9899:2018";
            volume = "C17";
            clause = "Sec. 7.15 / 7.17 / 7.23 / 7.26 / 7.28";
            normType = "shall";
        }
        doc /* Header `sys/time.h` shall declare ISO C17 and POSIX.1-2024 types, constants, and prototypes without host STL. */
    }

    requirement def <'POSIX-2024-C17-001-80'> IsoC17HeadersLeaf80 {
        @NormativeRef {
            'standard' = "ISO/IEC 9899:2018";
            volume = "C17";
            clause = "Sec. 7.15 / 7.17 / 7.23 / 7.26 / 7.28";
            normType = "shall";
        }
        doc /* Header `sys/times.h` shall declare ISO C17 and POSIX.1-2024 types, constants, and prototypes without host STL. */
    }

    requirement def <'POSIX-2024-C17-001-81'> IsoC17HeadersLeaf81 {
        @NormativeRef {
            'standard' = "ISO/IEC 9899:2018";
            volume = "C17";
            clause = "Sec. 7.15 / 7.17 / 7.23 / 7.26 / 7.28";
            normType = "shall";
        }
        doc /* Header `sys/ttydefaults.h` shall declare ISO C17 and POSIX.1-2024 types, constants, and prototypes without host STL. */
    }

    requirement def <'POSIX-2024-C17-001-82'> IsoC17HeadersLeaf82 {
        @NormativeRef {
            'standard' = "ISO/IEC 9899:2018";
            volume = "C17";
            clause = "Sec. 7.15 / 7.17 / 7.23 / 7.26 / 7.28";
            normType = "shall";
        }
        doc /* Header `sys/types.h` shall declare ISO C17 and POSIX.1-2024 types, constants, and prototypes without host STL. */
    }

    requirement def <'POSIX-2024-C17-001-83'> IsoC17HeadersLeaf83 {
        @NormativeRef {
            'standard' = "ISO/IEC 9899:2018";
            volume = "C17";
            clause = "Sec. 7.15 / 7.17 / 7.23 / 7.26 / 7.28";
            normType = "shall";
        }
        doc /* Header `sys/uio.h` shall declare ISO C17 and POSIX.1-2024 types, constants, and prototypes without host STL. */
    }

    requirement def <'POSIX-2024-C17-001-84'> IsoC17HeadersLeaf84 {
        @NormativeRef {
            'standard' = "ISO/IEC 9899:2018";
            volume = "C17";
            clause = "Sec. 7.15 / 7.17 / 7.23 / 7.26 / 7.28";
            normType = "shall";
        }
        doc /* Header `sys/un.h` shall declare ISO C17 and POSIX.1-2024 types, constants, and prototypes without host STL. */
    }

    requirement def <'POSIX-2024-C17-001-85'> IsoC17HeadersLeaf85 {
        @NormativeRef {
            'standard' = "ISO/IEC 9899:2018";
            volume = "C17";
            clause = "Sec. 7.15 / 7.17 / 7.23 / 7.26 / 7.28";
            normType = "shall";
        }
        doc /* Header `sys/utsname.h` shall declare ISO C17 and POSIX.1-2024 types, constants, and prototypes without host STL. */
    }

    requirement def <'POSIX-2024-C17-001-86'> IsoC17HeadersLeaf86 {
        @NormativeRef {
            'standard' = "ISO/IEC 9899:2018";
            volume = "C17";
            clause = "Sec. 7.15 / 7.17 / 7.23 / 7.26 / 7.28";
            normType = "shall";
        }
        doc /* Header `sys/vfs.h` shall declare ISO C17 and POSIX.1-2024 types, constants, and prototypes without host STL. */
    }

    requirement def <'POSIX-2024-C17-001-87'> IsoC17HeadersLeaf87 {
        @NormativeRef {
            'standard' = "ISO/IEC 9899:2018";
            volume = "C17";
            clause = "Sec. 7.15 / 7.17 / 7.23 / 7.26 / 7.28";
            normType = "shall";
        }
        doc /* Header `sys/wait.h` shall declare ISO C17 and POSIX.1-2024 types, constants, and prototypes without host STL. */
    }

    requirement def <'POSIX-2024-C17-001-88'> IsoC17HeadersLeaf88 {
        @NormativeRef {
            'standard' = "ISO/IEC 9899:2018";
            volume = "C17";
            clause = "Sec. 7.15 / 7.17 / 7.23 / 7.26 / 7.28";
            normType = "shall";
        }
        doc /* Header `syslog.h` shall declare ISO C17 and POSIX.1-2024 types, constants, and prototypes without host STL. */
    }

    requirement def <'POSIX-2024-C17-001-89'> IsoC17HeadersLeaf89 {
        @NormativeRef {
            'standard' = "ISO/IEC 9899:2018";
            volume = "C17";
            clause = "Sec. 7.15 / 7.17 / 7.23 / 7.26 / 7.28";
            normType = "shall";
        }
        doc /* Header `tar.h` shall declare ISO C17 and POSIX.1-2024 types, constants, and prototypes without host STL. */
    }

    requirement def <'POSIX-2024-C17-001-90'> IsoC17HeadersLeaf90 {
        @NormativeRef {
            'standard' = "ISO/IEC 9899:2018";
            volume = "C17";
            clause = "Sec. 7.15 / 7.17 / 7.23 / 7.26 / 7.28";
            normType = "shall";
        }
        doc /* Header `termios.h` shall declare ISO C17 and POSIX.1-2024 types, constants, and prototypes without host STL. */
    }

    requirement def <'POSIX-2024-C17-001-91'> IsoC17HeadersLeaf91 {
        @NormativeRef {
            'standard' = "ISO/IEC 9899:2018";
            volume = "C17";
            clause = "Sec. 7.15 / 7.17 / 7.23 / 7.26 / 7.28";
            normType = "shall";
        }
        doc /* Header `tgmath.h` shall declare ISO C17 and POSIX.1-2024 types, constants, and prototypes without host STL. */
    }

    requirement def <'POSIX-2024-C17-001-92'> IsoC17HeadersLeaf92 {
        @NormativeRef {
            'standard' = "ISO/IEC 9899:2018";
            volume = "C17";
            clause = "Sec. 7.15 / 7.17 / 7.23 / 7.26 / 7.28";
            normType = "shall";
        }
        doc /* Header `threads.h` shall declare ISO C17 and POSIX.1-2024 types, constants, and prototypes without host STL. */
    }

    requirement def <'POSIX-2024-C17-001-93'> IsoC17HeadersLeaf93 {
        @NormativeRef {
            'standard' = "ISO/IEC 9899:2018";
            volume = "C17";
            clause = "Sec. 7.15 / 7.17 / 7.23 / 7.26 / 7.28";
            normType = "shall";
        }
        doc /* Header `time.h` shall declare ISO C17 and POSIX.1-2024 types, constants, and prototypes without host STL. */
    }

    requirement def <'POSIX-2024-C17-001-94'> IsoC17HeadersLeaf94 {
        @NormativeRef {
            'standard' = "ISO/IEC 9899:2018";
            volume = "C17";
            clause = "Sec. 7.15 / 7.17 / 7.23 / 7.26 / 7.28";
            normType = "shall";
        }
        doc /* Header `uchar.h` shall declare ISO C17 and POSIX.1-2024 types, constants, and prototypes without host STL. */
    }

    requirement def <'POSIX-2024-C17-001-95'> IsoC17HeadersLeaf95 {
        @NormativeRef {
            'standard' = "ISO/IEC 9899:2018";
            volume = "C17";
            clause = "Sec. 7.15 / 7.17 / 7.23 / 7.26 / 7.28";
            normType = "shall";
        }
        doc /* Header `unistd.h` shall declare ISO C17 and POSIX.1-2024 types, constants, and prototypes without host STL. */
    }

    requirement def <'POSIX-2024-C17-001-96'> IsoC17HeadersLeaf96 {
        @NormativeRef {
            'standard' = "ISO/IEC 9899:2018";
            volume = "C17";
            clause = "Sec. 7.15 / 7.17 / 7.23 / 7.26 / 7.28";
            normType = "shall";
        }
        doc /* Header `utime.h` shall declare ISO C17 and POSIX.1-2024 types, constants, and prototypes without host STL. */
    }

    requirement def <'POSIX-2024-C17-001-97'> IsoC17HeadersLeaf97 {
        @NormativeRef {
            'standard' = "ISO/IEC 9899:2018";
            volume = "C17";
            clause = "Sec. 7.15 / 7.17 / 7.23 / 7.26 / 7.28";
            normType = "shall";
        }
        doc /* Header `utmpx.h` shall declare ISO C17 and POSIX.1-2024 types, constants, and prototypes without host STL. */
    }

    requirement def <'POSIX-2024-C17-001-98'> IsoC17HeadersLeaf98 {
        @NormativeRef {
            'standard' = "ISO/IEC 9899:2018";
            volume = "C17";
            clause = "Sec. 7.15 / 7.17 / 7.23 / 7.26 / 7.28";
            normType = "shall";
        }
        doc /* Header `wchar.h` shall declare ISO C17 and POSIX.1-2024 types, constants, and prototypes without host STL. */
    }

    requirement def <'POSIX-2024-C17-001-99'> IsoC17HeadersLeaf99 {
        @NormativeRef {
            'standard' = "ISO/IEC 9899:2018";
            volume = "C17";
            clause = "Sec. 7.15 / 7.17 / 7.23 / 7.26 / 7.28";
            normType = "shall";
        }
        doc /* Header `wctype.h` shall declare ISO C17 and POSIX.1-2024 types, constants, and prototypes without host STL. */
    }

    requirement def <'POSIX-2024-C17-001-100'> IsoC17HeadersLeaf100 {
        @NormativeRef {
            'standard' = "ISO/IEC 9899:2018";
            volume = "C17";
            clause = "Sec. 7.15 / 7.17 / 7.23 / 7.26 / 7.28";
            normType = "shall";
        }
        doc /* Header `wordexp.h` shall declare ISO C17 and POSIX.1-2024 types, constants, and prototypes without host STL. */
    }

    requirement def <'POSIX-2024-C17-001-101'> IsoC17HeadersLeaf101 {
        @NormativeRef {
            'standard' = "ISO/IEC 9899:2018";
            volume = "C17";
            clause = "Sec. 7.15 / 7.17 / 7.23 / 7.26 / 7.28";
            normType = "shall";
        }
        doc /* The allocator core shall provide freestanding C17 heap blocks with alignment and magic validation. */
    }

    requirement def <'POSIX-2024-C17-001-102'> IsoC17HeadersLeaf102 {
        @NormativeRef {
            'standard' = "ISO/IEC 9899:2018";
            volume = "C17";
            clause = "Sec. 7.15 / 7.17 / 7.23 / 7.26 / 7.28";
            normType = "shall";
        }
        doc /* The floating-point environment core shall manage x86_64 MXCSR rounding modes and exception flags. */
    }

    requirement def <'POSIX-2024-C17-001-103'> IsoC17HeadersLeaf103 {
        @NormativeRef {
            'standard' = "ISO/IEC 9899:2018";
            volume = "C17";
            clause = "Sec. 7.15 / 7.17 / 7.23 / 7.26 / 7.28";
            normType = "shall";
        }
        doc /* The math core shall compute IEEE 754 transcendental, rounding, and classification functions safely. */
    }

    requirement def <'POSIX-2024-C17-001-104'> IsoC17HeadersLeaf104 {
        @NormativeRef {
            'standard' = "ISO/IEC 9899:2018";
            volume = "C17";
            clause = "Sec. 7.15 / 7.17 / 7.23 / 7.26 / 7.28";
            normType = "shall";
        }
        doc /* The formatted I/O core shall parse C17 printf and scanf conversions within caller buffer bounds. */
    }

    requirement def <'POSIX-2024-C17-001-105'> IsoC17HeadersLeaf105 {
        @NormativeRef {
            'standard' = "ISO/IEC 9899:2018";
            volume = "C17";
            clause = "Sec. 7.15 / 7.17 / 7.23 / 7.26 / 7.28";
            normType = "shall";
        }
        doc /* The runtime core shall initialise process arguments, environment pointers, and exit callbacks safely. */
    }

    requirement def <'POSIX-2024-C17-001-106'> IsoC17HeadersLeaf106 {
        @NormativeRef {
            'standard' = "ISO/IEC 9899:2018";
            volume = "C17";
            clause = "Sec. 7.15 / 7.17 / 7.23 / 7.26 / 7.28";
            normType = "shall";
        }
        doc /* The stdio buffer core shall track stream positions, EOF flags, and bounded line buffers. */
    }

    requirement def <'POSIX-2024-C17-001-107'> IsoC17HeadersLeaf107 {
        @NormativeRef {
            'standard' = "ISO/IEC 9899:2018";
            volume = "C17";
            clause = "Sec. 7.15 / 7.17 / 7.23 / 7.26 / 7.28";
            normType = "shall";
        }
        doc /* The C runtime entry shall initialise TLS, invoke constructors, call main, and exit cleanly. */
    }

    requirement def <'POSIX-2024-C17-001-108'> IsoC17HeadersLeaf108 {
        @NormativeRef {
            'standard' = "ISO/IEC 9899:2018";
            volume = "C17";
            clause = "Sec. 7.15 / 7.17 / 7.23 / 7.26 / 7.28";
            normType = "shall";
        }
        doc /* The C runtime support shall implement environ management, atexit dispatch, and abort termination. */
    }

    requirement def <'POSIX-2024-C17-001-109'> IsoC17HeadersLeaf109 {
        @NormativeRef {
            'standard' = "ISO/IEC 9899:2018";
            volume = "C17";
            clause = "Sec. 7.15 / 7.17 / 7.23 / 7.26 / 7.28";
            normType = "shall";
        }
        doc /* The IPC client shall marshal libc requests over per-process SharedIpcBuffer mappings safely. */
    }

    requirement def <'POSIX-2024-C17-001-110'> IsoC17HeadersLeaf110 {
        @NormativeRef {
            'standard' = "ISO/IEC 9899:2018";
            volume = "C17";
            clause = "Sec. 7.15 / 7.17 / 7.23 / 7.26 / 7.28";
            normType = "shall";
        }
        doc /* The IPC client header shall declare thread-safe server call wrappers and shared buffer accessors. */
    }

    requirement def <'POSIX-2024-C17-001-111'> IsoC17HeadersLeaf111 {
        @NormativeRef {
            'standard' = "ISO/IEC 9899:2018";
            volume = "C17";
            clause = "Sec. 7.15 / 7.17 / 7.23 / 7.26 / 7.28";
            normType = "shall";
        }
        doc /* The fenv wrapper shall expose ISO C17 fegetround, fesetround, and exception-flag interfaces. */
    }

    requirement def <'POSIX-2024-C17-001-112'> IsoC17HeadersLeaf112 {
        @NormativeRef {
            'standard' = "ISO/IEC 9899:2018";
            volume = "C17";
            clause = "Sec. 7.15 / 7.17 / 7.23 / 7.26 / 7.28";
            normType = "shall";
        }
        doc /* The math library shall expose ISO C17 libm double and float functions cleanly. */
    }

    requirement def <'POSIX-2024-C17-001-113'> IsoC17HeadersLeaf113 {
        @NormativeRef {
            'standard' = "ISO/IEC 9899:2018";
            volume = "C17";
            clause = "Sec. 7.15 / 7.17 / 7.23 / 7.26 / 7.28";
            normType = "shall";
        }
        doc /* The stdio library shall implement ISO C17 buffered file, string, and console I/O streams. */
    }

    requirement def <'POSIX-2024-C17-001-114'> IsoC17HeadersLeaf114 {
        @NormativeRef {
            'standard' = "ISO/IEC 9899:2018";
            volume = "C17";
            clause = "Sec. 7.15 / 7.17 / 7.23 / 7.26 / 7.28";
            normType = "shall";
        }
        doc /* The malloc library shall implement ISO C17 dynamic allocation over kernel VmMap regions. */
    }

    requirement def <'POSIX-2024-C17-001-115'> IsoC17HeadersLeaf115 {
        @NormativeRef {
            'standard' = "ISO/IEC 9899:2018";
            volume = "C17";
            clause = "Sec. 7.15 / 7.17 / 7.23 / 7.26 / 7.28";
            normType = "shall";
        }
        doc /* The stdlib library shall expose ISO C17 conversions, sorting, pseudorandom, and process exit APIs. */
    }

    requirement def <'POSIX-2024-C17-002-01'> IsoC17FunctionsLeaf01 {
        @NormativeRef {
            'standard' = "ISO/IEC 9899:2018";
            volume = "C17";
            clause = "Sec. 7.22.3.1 / 7.22.4.7 / 7.27.2.5";
            normType = "shall";
        }
        doc /* The stdlib core shall implement overflow-safe integer parsing, sorting, searching, and multibyte conversions. */
    }

    requirement def <'POSIX-2024-C17-002-02'> IsoC17FunctionsLeaf02 {
        @NormativeRef {
            'standard' = "ISO/IEC 9899:2018";
            volume = "C17";
            clause = "Sec. 7.22.3.1 / 7.22.4.7 / 7.27.2.5";
            normType = "shall";
        }
        doc /* The user allocator shall enforce alignment guards, magic sentinels, and double-free rejection safely. */
    }

    requirement def <'POSIX-2024-C17-002-03'> IsoC17FunctionsLeaf03 {
        @NormativeRef {
            'standard' = "ISO/IEC 9899:2018";
            volume = "C17";
            clause = "Sec. 7.22.3.1 / 7.22.4.7 / 7.27.2.5";
            normType = "shall";
        }
        doc /* The malloc frontend shall expose thread-safe C17 allocation, reallocation, and aligned-alloc interfaces. */
    }

    requirement def <'POSIX-2024-STR-001-01'> BoundedStringAndMemoryApisLeaf01 {
        @NormativeRef {
            'standard' = "IEEE Std 1003.1-2024";
            volume = "XSH";
            clause = "Sec. 3";
            normType = "shall";
        }
        doc /* The string core shall implement bounded string, memory, token, and error-formatting routines safely. */
    }

    requirement def <'POSIX-2024-STR-001-02'> BoundedStringAndMemoryApisLeaf02 {
        @NormativeRef {
            'standard' = "IEEE Std 1003.1-2024";
            volume = "XSH";
            clause = "Sec. 3";
            normType = "shall";
        }
        doc /* The iconv core shall transcode UTF-8, ASCII, and ISO-8859-1 byte streams with bounds checks. */
    }

    requirement def <'POSIX-2024-STR-001-03'> BoundedStringAndMemoryApisLeaf03 {
        @NormativeRef {
            'standard' = "IEEE Std 1003.1-2024";
            volume = "XSH";
            clause = "Sec. 3";
            normType = "shall";
        }
        doc /* The locale core shall manage POSIX locale categories, numeric formatting, and character classification tables. */
    }

    requirement def <'POSIX-2024-STR-001-04'> BoundedStringAndMemoryApisLeaf04 {
        @NormativeRef {
            'standard' = "IEEE Std 1003.1-2024";
            volume = "XSH";
            clause = "Sec. 3";
            normType = "shall";
        }
        doc /* The pattern core shall evaluate fnmatch globs and POSIX regular expressions within fixed recursion bounds. */
    }

    requirement def <'POSIX-2024-STR-001-05'> BoundedStringAndMemoryApisLeaf05 {
        @NormativeRef {
            'standard' = "IEEE Std 1003.1-2024";
            volume = "XSH";
            clause = "Sec. 3";
            normType = "shall";
        }
        doc /* The search core shall implement bounded hash tables, binary trees, and linear search helpers. */
    }

    requirement def <'POSIX-2024-STR-001-06'> BoundedStringAndMemoryApisLeaf06 {
        @NormativeRef {
            'standard' = "IEEE Std 1003.1-2024";
            volume = "XSH";
            clause = "Sec. 3";
            normType = "shall";
        }
        doc /* The syslog core shall format log priorities, facility codes, and bounded diagnostic messages safely. */
    }

    requirement def <'POSIX-2024-STR-001-07'> BoundedStringAndMemoryApisLeaf07 {
        @NormativeRef {
            'standard' = "IEEE Std 1003.1-2024";
            volume = "XSH";
            clause = "Sec. 3";
            normType = "shall";
        }
        doc /* The time-and-path core shall format calendar timestamps and normalise canonical pathnames without overflow. */
    }

    requirement def <'POSIX-2024-STR-001-08'> BoundedStringAndMemoryApisLeaf08 {
        @NormativeRef {
            'standard' = "IEEE Std 1003.1-2024";
            volume = "XSH";
            clause = "Sec. 3";
            normType = "shall";
        }
        doc /* The wordexp core shall expand shell words, quotes, and parameters within bounded output buffers. */
    }

    requirement def <'POSIX-2024-STR-001-09'> BoundedStringAndMemoryApisLeaf09 {
        @NormativeRef {
            'standard' = "IEEE Std 1003.1-2024";
            volume = "XSH";
            clause = "Sec. 3";
            normType = "shall";
        }
        doc /* The printf-scanf core shall parse format specifiers and render bounded numeric and string outputs. */
    }

    requirement def <'POSIX-2024-STR-001-10'> BoundedStringAndMemoryApisLeaf10 {
        @NormativeRef {
            'standard' = "IEEE Std 1003.1-2024";
            volume = "XSH";
            clause = "Sec. 3";
            normType = "shall";
        }
        doc /* The stdio core shall manage buffered stream positions, ungetc slots, and error flags safely. */
    }

    requirement def <'POSIX-2024-STR-001-11'> BoundedStringAndMemoryApisLeaf11 {
        @NormativeRef {
            'standard' = "IEEE Std 1003.1-2024";
            volume = "XSH";
            clause = "Sec. 3";
            normType = "shall";
        }
        doc /* The iconv wrapper shall expose POSIX iconv_open, iconv, and iconv_close entry points safely. */
    }

    requirement def <'POSIX-2024-STR-001-12'> BoundedStringAndMemoryApisLeaf12 {
        @NormativeRef {
            'standard' = "IEEE Std 1003.1-2024";
            volume = "XSH";
            clause = "Sec. 3";
            normType = "shall";
        }
        doc /* The locale wrapper shall expose setlocale, newlocale, uselocale, and gettext entry points safely. */
    }

    requirement def <'POSIX-2024-STR-001-13'> BoundedStringAndMemoryApisLeaf13 {
        @NormativeRef {
            'standard' = "IEEE Std 1003.1-2024";
            volume = "XSH";
            clause = "Sec. 3";
            normType = "shall";
        }
        doc /* The search wrapper shall expose POSIX hcreate, tsearch, lsearch, and qsort_r entry points. */
    }

    requirement def <'POSIX-2024-STR-001-14'> BoundedStringAndMemoryApisLeaf14 {
        @NormativeRef {
            'standard' = "IEEE Std 1003.1-2024";
            volume = "XSH";
            clause = "Sec. 3";
            normType = "shall";
        }
        doc /* The syslog wrapper shall expose openlog, syslog, setlogmask, and closelog over system IPC. */
    }

    requirement def <'POSIX-2024-STR-001-15'> BoundedStringAndMemoryApisLeaf15 {
        @NormativeRef {
            'standard' = "IEEE Std 1003.1-2024";
            volume = "XSH";
            clause = "Sec. 3";
            normType = "shall";
        }
        doc /* The wordexp wrapper shall expose wordexp and wordfree using bounded heap allocations safely. */
    }

    requirement def <'POSIX-2024-STR-001-16'> BoundedStringAndMemoryApisLeaf16 {
        @NormativeRef {
            'standard' = "IEEE Std 1003.1-2024";
            volume = "XSH";
            clause = "Sec. 3";
            normType = "shall";
        }
        doc /* The stdio wrapper shall expose thread-safe POSIX FILE streams, formatting, and temporary-file interfaces. */
    }

    requirement def <'POSIX-2024-STR-001-17'> BoundedStringAndMemoryApisLeaf17 {
        @NormativeRef {
            'standard' = "IEEE Std 1003.1-2024";
            volume = "XSH";
            clause = "Sec. 3";
            normType = "shall";
        }
        doc /* The string wrapper shall expose ISO C17 and POSIX string, memory, and strerror interfaces. */
    }

    requirement def <'POSIX-2024-FD-001-01'> CloseOnForkFlagsLeaf01 {
        @NormativeRef {
            'standard' = "IEEE Std 1003.1-2024";
            volume = "XSH";
            clause = "Sec. 2.5.1";
            normType = "shall";
        }
        doc /* The descriptor table shall enforce atomic FD_CLOEXEC, FD_CLOFORK, and bounded slot allocation. */
    }

    requirement def <'POSIX-2024-FD-001-02'> CloseOnForkFlagsLeaf02 {
        @NormativeRef {
            'standard' = "IEEE Std 1003.1-2024";
            volume = "XSH";
            clause = "Sec. 2.5.1";
            normType = "shall";
        }
        doc /* The filesystem client shall marshal open, dup, fcntl, stat, and directory IPC calls safely. */
    }

    requirement def <'POSIX-2024-FD-001-03'> CloseOnForkFlagsLeaf03 {
        @NormativeRef {
            'standard' = "IEEE Std 1003.1-2024";
            volume = "XSH";
            clause = "Sec. 2.5.1";
            normType = "shall";
        }
        doc /* The mount-entry client shall parse static mount table entries into caller-supplied buffers safely. */
    }

    requirement def <'POSIX-2024-FD-001-04'> CloseOnForkFlagsLeaf04 {
        @NormativeRef {
            'standard' = "IEEE Std 1003.1-2024";
            volume = "XSH";
            clause = "Sec. 2.5.1";
            normType = "shall";
        }
        doc /* The process client shall marshal fork, exec, wait, credential, and rlimit syscalls safely. */
    }

    requirement def <'POSIX-2024-FD-001-05'> CloseOnForkFlagsLeaf05 {
        @NormativeRef {
            'standard' = "IEEE Std 1003.1-2024";
            volume = "XSH";
            clause = "Sec. 2.5.1";
            normType = "shall";
        }
        doc /* The terminal client shall marshal termios, pseudoterminal, and ioctl requests over POSIX IPC. */
    }

    requirement def <'POSIX-2024-FD-002-01'> AtomicFdCreationApisLeaf01 {
        @NormativeRef {
            'standard' = "IEEE Std 1003.1-2024";
            volume = "XSH";
            clause = "pipe / dup / accept / mkstemp / socket";
            normType = "shall";
        }
        doc /* The POSIX server shall enforce FD_CLOFORK filtering atomically during process fork duplication. */
    }

    requirement def <'POSIX-2024-FD-002-02'> AtomicFdCreationApisLeaf02 {
        @NormativeRef {
            'standard' = "IEEE Std 1003.1-2024";
            volume = "XSH";
            clause = "pipe / dup / accept / mkstemp / socket";
            normType = "shall";
        }
        doc /* The spawn client shall apply file actions and spawn attributes before executing child images. */
    }

    requirement def <'POSIX-2024-FS-001-01'> Issue8FsSpawnAndDevctlApisLeaf01 {
        @NormativeRef {
            'standard' = "IEEE Std 1003.1-2024";
            volume = "XSH";
            clause = "close / posix_getdents / posix_spawn_file_actions_addchdir / posix_devctl";
            normType = "shall";
        }
        doc /* The spawn core shall store bounded posix_spawn file actions and scheduling attributes safely. */
    }

    requirement def <'POSIX-2024-FS-001-02'> Issue8FsSpawnAndDevctlApisLeaf02 {
        @NormativeRef {
            'standard' = "IEEE Std 1003.1-2024";
            volume = "XSH";
            clause = "close / posix_getdents / posix_spawn_file_actions_addchdir / posix_devctl";
            normType = "shall";
        }
        doc /* The ftw core shall track bounded directory-walk depth and visited inode pairs without cycles. */
    }

    requirement def <'POSIX-2024-FS-001-03'> Issue8FsSpawnAndDevctlApisLeaf03 {
        @NormativeRef {
            'standard' = "IEEE Std 1003.1-2024";
            volume = "XSH";
            clause = "close / posix_getdents / posix_spawn_file_actions_addchdir / posix_devctl";
            normType = "shall";
        }
        doc /* The ftw wrapper shall traverse directory trees and invoke user callbacks per POSIX nftw. */
    }

    requirement def <'POSIX-2024-FS-001-04'> Issue8FsSpawnAndDevctlApisLeaf04 {
        @NormativeRef {
            'standard' = "IEEE Std 1003.1-2024";
            volume = "XSH";
            clause = "close / posix_getdents / posix_spawn_file_actions_addchdir / posix_devctl";
            normType = "shall";
        }
        doc /* The miscellaneous POSIX wrapper shall expose sysconf, pathconf, getentropy, and uname safely. */
    }

    requirement def <'POSIX-2024-FS-001-05'> Issue8FsSpawnAndDevctlApisLeaf05 {
        @NormativeRef {
            'standard' = "IEEE Std 1003.1-2024";
            volume = "XSH";
            clause = "close / posix_getdents / posix_spawn_file_actions_addchdir / posix_devctl";
            normType = "shall";
        }
        doc /* The message-queue wrapper shall marshal POSIX mq_open, mq_send, and mq_receive IPC calls. */
    }

    requirement def <'POSIX-2024-FS-001-06'> Issue8FsSpawnAndDevctlApisLeaf06 {
        @NormativeRef {
            'standard' = "IEEE Std 1003.1-2024";
            volume = "XSH";
            clause = "close / posix_getdents / posix_spawn_file_actions_addchdir / posix_devctl";
            normType = "shall";
        }
        doc /* The time and System V wrapper shall marshal clocks, timers, shm, sem, and msg syscalls. */
    }

    requirement def <'POSIX-2024-FS-001-07'> Issue8FsSpawnAndDevctlApisLeaf07 {
        @NormativeRef {
            'standard' = "IEEE Std 1003.1-2024";
            volume = "XSH";
            clause = "close / posix_getdents / posix_spawn_file_actions_addchdir / posix_devctl";
            normType = "shall";
        }
        doc /* The utility wrapper shall expose getopt, glob, regex, and fnmatch interfaces safely. */
    }

    requirement def <'POSIX-2024-SYNC-001-01'> ClockWaitSyncApisLeaf01 {
        @NormativeRef {
            'standard' = "IEEE Std 1003.1-2024";
            volume = "XSH";
            clause = "pthread_cond_clockwait / sem_clockwait / mq_clockreceive";
            normType = "shall";
        }
        doc /* The synchronisation core shall enforce mutex, condvar, rwlock, barrier, and clockwait timeout invariants. */
    }

    requirement def <'POSIX-2024-SYNC-001-02'> ClockWaitSyncApisLeaf02 {
        @NormativeRef {
            'standard' = "IEEE Std 1003.1-2024";
            volume = "XSH";
            clause = "pthread_cond_clockwait / sem_clockwait / mq_clockreceive";
            normType = "shall";
        }
        doc /* The libc runtime core shall manage atexit handlers, environment storage, and TLS layout safely. */
    }

    requirement def <'POSIX-2024-SYNC-001-03'> ClockWaitSyncApisLeaf03 {
        @NormativeRef {
            'standard' = "IEEE Std 1003.1-2024";
            volume = "XSH";
            clause = "pthread_cond_clockwait / sem_clockwait / mq_clockreceive";
            normType = "shall";
        }
        doc /* The asynchronous I/O module shall execute POSIX aio_read, aio_write, and aio_suspend requests safely. */
    }

    requirement def <'POSIX-2024-SYNC-001-04'> ClockWaitSyncApisLeaf04 {
        @NormativeRef {
            'standard' = "IEEE Std 1003.1-2024";
            volume = "XSH";
            clause = "pthread_cond_clockwait / sem_clockwait / mq_clockreceive";
            normType = "shall";
        }
        doc /* The pthread library shall implement threads, mutexes, condvars, rwlocks, and futex clockwait safely. */
    }

    requirement def <'POSIX-2024-SEC-001-01'> GetentropyCsprngLeaf01 {
        @NormativeRef {
            'standard' = "IEEE Std 1003.1-2024";
            volume = "XSH";
            clause = "getentropy";
            normType = "shall";
        }
        doc /* The kernel bootstrap shall seed the CSPRNG from boot entropy before starting userspace servers. */
    }

    requirement def <'POSIX-2024-SEC-001-02'> GetentropyCsprngLeaf02 {
        @NormativeRef {
            'standard' = "IEEE Std 1003.1-2024";
            volume = "XSH";
            clause = "getentropy";
            normType = "shall";
        }
        doc /* The entropy module shall generate ChaCha20 random bytes and enforce the 256-byte getentropy cap. */
    }

    requirement def <'POSIX-2024-SIG-001-01'> SignalPollPtyAndLoaderApisLeaf01 {
        @NormativeRef {
            'standard' = "IEEE Std 1003.1-2024";
            volume = "XSH";
            clause = "sig2str / ppoll / ptsname / dladdr / realpath";
            normType = "shall";
        }
        doc /* The signal helper core shall validate signal numbers, sigset bitmasks, and sigaction flags safely. */
    }

    requirement def <'POSIX-2024-SIG-001-02'> SignalPollPtyAndLoaderApisLeaf02 {
        @NormativeRef {
            'standard' = "IEEE Std 1003.1-2024";
            volume = "XSH";
            clause = "sig2str / ppoll / ptsname / dladdr / realpath";
            normType = "shall";
        }
        doc /* The signal client shall marshal sigaction, sigprocmask, sigwait, and sigqueue syscalls safely. */
    }

    requirement def <'POSIX-2024-SH-001-01'> Issue8ShellComplianceLeaf01 {
        @NormativeRef {
            'standard' = "IEEE Std 1003.1-2024";
            volume = "XCU";
            clause = "Sec. 2.2.4 / set / read";
            normType = "shall";
        }
        doc /* The compliance verifier shall boot VictoriOS in QEMU and test all 89 sovereign utilities. */
    }

    requirement def <'POSIX-2024-SH-001-02'> Issue8ShellComplianceLeaf02 {
        @NormativeRef {
            'standard' = "IEEE Std 1003.1-2024";
            volume = "XCU";
            clause = "Sec. 2.2.4 / set / read";
            normType = "shall";
        }
        doc /* The pattern core shall match shell globs and extended regular expressions within bounded stacks. */
    }

    requirement def <'POSIX-2024-SH-001-03'> Issue8ShellComplianceLeaf03 {
        @NormativeRef {
            'standard' = "IEEE Std 1003.1-2024";
            volume = "XCU";
            clause = "Sec. 2.2.4 / set / read";
            normType = "shall";
        }
        doc /* The wordexp core shall validate shell expansion syntax and enforce bounded word-vector limits. */
    }

    requirement def <'POSIX-2024-SH-001-04'> Issue8ShellComplianceLeaf04 {
        @NormativeRef {
            'standard' = "IEEE Std 1003.1-2024";
            volume = "XCU";
            clause = "Sec. 2.2.4 / set / read";
            normType = "shall";
        }
        doc /* Header wordexp.h shall declare wordexp_t, WRDE flags, and POSIX word-expansion prototypes. */
    }

    requirement def <'POSIX-2024-SH-001-05'> Issue8ShellComplianceLeaf05 {
        @NormativeRef {
            'standard' = "IEEE Std 1003.1-2024";
            volume = "XCU";
            clause = "Sec. 2.2.4 / set / read";
            normType = "shall";
        }
        doc /* The wordexp client shall execute bounded shell word expansion and release allocated vectors cleanly. */
    }
}
