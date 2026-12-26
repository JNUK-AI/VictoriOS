package VictoriosPosix2024Requirements {
    doc /* POSIX.1-2024 (Issue 8) and ISO C17 compliance delta requirements. */
    private import VictoriosNormativeRef::*;

    requirement def <'POSIX-2024-FTM-001'> FeatureTestMacros {
        @NormativeRef {
            'standard' = "IEEE Std 1003.1-2024";
            volume = "XBD";
            clause = "Sec. 2.2.1";
            normType = "shall";}
        doc /* Headers shall define the standard feature-test macros for the 2024 issue. */}

    requirement def <'POSIX-2024-REM-001'> RemovedIssue7Interfaces {
        @NormativeRef {
            'standard' = "IEEE Std 1003.1-2024";
            volume = "XSH";
            clause = "Sec. 1.7";
            normType = "shall";}
        doc /* Headers shall gate removed legacy interfaces behind compatibility feature guards. */}

    requirement def <'POSIX-2024-C17-001'> IsoC17Headers {
        @NormativeRef {
            'standard' = "ISO/IEC 9899:2018";
            volume = "C17";
            clause = "Sec. 7.15 / 7.17 / 7.23 / 7.26 / 7.28";
            normType = "shall";}
        doc /* The C library shall provide standard headers and seed dynamic stack canaries. */}

    requirement def <'POSIX-2024-XBD-001'> PosixXbdSystemHeaders {
        @NormativeRef {
            'standard' = "IEEE Std 1003.1-2024";
            volume = "XBD";
            clause = "Sec. 14";
            normType = "shall";}
        doc /* The C library shall provide POSIX.1-2024 system headers matching standard definitions. */}

    requirement def <'VICTORIOS-LIBC-EXT-001'> CompatibilityExtensionHeaders {
        @NormativeRef {
            'standard' = "VICTORIOS-ABI";
            volume = "Libc Extensions";
            clause = "GNU/BSD Compatibility Headers";
            normType = "shall";}
        doc /* Extension headers shall expose compatibility declarations under explicit feature guards. */}

    requirement def <'POSIX-2024-C17-002'> IsoC17Functions {
        @NormativeRef {
            'standard' = "ISO/IEC 9899:2018";
            volume = "C17";
            clause = "Sec. 7.22.3.1 / 7.22.4.7 / 7.27.2.5";
            normType = "shall";}
        doc /* The C library shall implement aligned allocation, quick exit, and clock retrieval safely. */}

    requirement def <'POSIX-2024-STR-001'> BoundedStringAndMemoryApis {
        @NormativeRef {
            'standard' = "IEEE Std 1003.1-2024";
            volume = "XSH";
            clause = "Sec. 3";
            normType = "shall";}
        doc /* The C library shall provide bounded string, memory, sorting, and stream helpers. */}

    requirement def <'POSIX-2024-FD-001'> CloseOnForkFlags {
        @NormativeRef {
            'standard' = "IEEE Std 1003.1-2024";
            volume = "XSH";
            clause = "Sec. 2.5.1";
            normType = "shall";}
        doc /* Servers shall preserve close-on-fork descriptor flags across file and socket operations. */}

    requirement def <'POSIX-2024-FD-002'> AtomicFdCreationApis {
        @NormativeRef {
            'standard' = "IEEE Std 1003.1-2024";
            volume = "XSH";
            clause = "pipe / dup / accept / mkstemp / socket";
            normType = "shall";}
        doc /* The C library shall implement atomic descriptor creation flags without race windows. */}

    requirement def <'POSIX-2024-FS-001'> Issue8FsSpawnAndDevctlApis {
        @NormativeRef {
            'standard' = "IEEE Std 1003.1-2024";
            volume = "XSH";
            clause = "close / posix_getdents / posix_spawn_file_actions_addchdir / posix_devctl";
            normType = "shall";}
        doc /* The C library shall provide restart-safe close, directory reads, and device control. */}

    requirement def <'POSIX-2024-SYNC-001'> ClockWaitSyncApis {
        @NormativeRef {
            'standard' = "IEEE Std 1003.1-2024";
            volume = "XSH";
            clause = "pthread_cond_clockwait / sem_clockwait / mq_clockreceive";
            normType = "shall";}
        doc /* The C library shall implement clock-based waits, guard pages, and safe stack reclamation. */}

    requirement def <'POSIX-2024-SEC-001'> GetentropyCsprng {
        @NormativeRef {
            'standard' = "IEEE Std 1003.1-2024";
            volume = "XSH";
            clause = "getentropy";
            normType = "shall";}
        doc /* The entropy interface shall return up to 256 random bytes from a seeded generator. */}

    requirement def <'POSIX-2024-SIG-001'> SignalPollPtyAndLoaderApis {
        @NormativeRef {
            'standard' = "IEEE Std 1003.1-2024";
            volume = "XSH";
            clause = "sig2str / ppoll / ptsname / dladdr / realpath";
            normType = "shall";}
        doc /* The C library shall implement signal naming, timed polling, terminals, and loader queries. */}

    requirement def <'POSIX-2024-SH-001'> Issue8ShellCompliance {
        @NormativeRef {
            'standard' = "IEEE Std 1003.1-2024";
            volume = "XCU";
            clause = "Sec. 2.2.4 / set / read";
            normType = "shall";}
        doc /* The shell shall support Issue 8 quoting, pipeline status, and bounded pattern expansion. */}

    requirement def <'POSIX-2024-C17-001-101'> IsoC17HeadersLeaf101 {
        @NormativeRef {
            'standard' = "ISO/IEC 9899:2018";
            volume = "C17";
            clause = "Sec. 7.15 / 7.17 / 7.23 / 7.26 / 7.28";
            normType = "shall";}
        doc /* The allocator core shall provide freestanding C17 heap blocks with alignment and magic validation. */}

    requirement def <'POSIX-2024-C17-001-102'> IsoC17HeadersLeaf102 {
        @NormativeRef {
            'standard' = "ISO/IEC 9899:2018";
            volume = "C17";
            clause = "Sec. 7.15 / 7.17 / 7.23 / 7.26 / 7.28";
            normType = "shall";}
        doc /* The floating-point environment core shall manage x86_64 MXCSR rounding modes and exception flags. */}

    requirement def <'POSIX-2024-C17-001-103'> IsoC17HeadersLeaf103 {
        @NormativeRef {
            'standard' = "ISO/IEC 9899:2018";
            volume = "C17";
            clause = "Sec. 7.15 / 7.17 / 7.23 / 7.26 / 7.28";
            normType = "shall";}
        doc /* The math core shall compute IEEE 754 transcendental, rounding, and classification functions safely. */}

    requirement def <'POSIX-2024-C17-001-104'> IsoC17HeadersLeaf104 {
        @NormativeRef {
            'standard' = "ISO/IEC 9899:2018";
            volume = "C17";
            clause = "Sec. 7.15 / 7.17 / 7.23 / 7.26 / 7.28";
            normType = "shall";}
        doc /* The formatted I/O core shall parse C17 printf and scanf conversions within caller buffer bounds. */}

    requirement def <'POSIX-2024-C17-001-105'> IsoC17HeadersLeaf105 {
        @NormativeRef {
            'standard' = "ISO/IEC 9899:2018";
            volume = "C17";
            clause = "Sec. 7.15 / 7.17 / 7.23 / 7.26 / 7.28";
            normType = "shall";}
        doc /* The runtime core shall initialise process arguments, environment pointers, and exit callbacks safely. */}

    requirement def <'POSIX-2024-C17-001-106'> IsoC17HeadersLeaf106 {
        @NormativeRef {
            'standard' = "ISO/IEC 9899:2018";
            volume = "C17";
            clause = "Sec. 7.15 / 7.17 / 7.23 / 7.26 / 7.28";
            normType = "shall";}
        doc /* The stdio buffer core shall track stream positions, EOF flags, and bounded line buffers. */}

    requirement def <'POSIX-2024-C17-001-107'> IsoC17HeadersLeaf107 {
        @NormativeRef {
            'standard' = "ISO/IEC 9899:2018";
            volume = "C17";
            clause = "Sec. 7.15 / 7.17 / 7.23 / 7.26 / 7.28";
            normType = "shall";}
        doc /* The C runtime entry shall initialise TLS, invoke constructors, call main, and exit cleanly. */}

    requirement def <'POSIX-2024-C17-001-108'> IsoC17HeadersLeaf108 {
        @NormativeRef {
            'standard' = "ISO/IEC 9899:2018";
            volume = "C17";
            clause = "Sec. 7.15 / 7.17 / 7.23 / 7.26 / 7.28";
            normType = "shall";}
        doc /* The C runtime support shall implement environ management, atexit dispatch, and abort termination. */}

    requirement def <'POSIX-2024-C17-001-109'> IsoC17HeadersLeaf109 {
        @NormativeRef {
            'standard' = "ISO/IEC 9899:2018";
            volume = "C17";
            clause = "Sec. 7.15 / 7.17 / 7.23 / 7.26 / 7.28";
            normType = "shall";}
        doc /* The IPC client shall marshal libc requests over per-process SharedIpcBuffer mappings safely. */}

    requirement def <'POSIX-2024-C17-001-110'> IsoC17HeadersLeaf110 {
        @NormativeRef {
            'standard' = "ISO/IEC 9899:2018";
            volume = "C17";
            clause = "Sec. 7.15 / 7.17 / 7.23 / 7.26 / 7.28";
            normType = "shall";}
        doc /* The IPC client header shall declare thread-safe server call wrappers and shared buffer accessors. */}

    requirement def <'POSIX-2024-C17-001-111'> IsoC17HeadersLeaf111 {
        @NormativeRef {
            'standard' = "ISO/IEC 9899:2018";
            volume = "C17";
            clause = "Sec. 7.15 / 7.17 / 7.23 / 7.26 / 7.28";
            normType = "shall";}
        doc /* The fenv wrapper shall expose ISO C17 fegetround, fesetround, and exception-flag interfaces. */}

    requirement def <'POSIX-2024-C17-001-112'> IsoC17HeadersLeaf112 {
        @NormativeRef {
            'standard' = "ISO/IEC 9899:2018";
            volume = "C17";
            clause = "Sec. 7.15 / 7.17 / 7.23 / 7.26 / 7.28";
            normType = "shall";}
        doc /* The math library shall expose ISO C17 libm double and float functions cleanly. */}

    requirement def <'POSIX-2024-C17-001-113'> IsoC17HeadersLeaf113 {
        @NormativeRef {
            'standard' = "ISO/IEC 9899:2018";
            volume = "C17";
            clause = "Sec. 7.15 / 7.17 / 7.23 / 7.26 / 7.28";
            normType = "shall";}
        doc /* The stdio library shall implement ISO C17 buffered file, string, and console I/O streams. */}

    requirement def <'POSIX-2024-C17-001-114'> IsoC17HeadersLeaf114 {
        @NormativeRef {
            'standard' = "ISO/IEC 9899:2018";
            volume = "C17";
            clause = "Sec. 7.15 / 7.17 / 7.23 / 7.26 / 7.28";
            normType = "shall";}
        doc /* The malloc library shall implement ISO C17 dynamic allocation over kernel VmMap regions. */}

    requirement def <'POSIX-2024-C17-001-115'> IsoC17HeadersLeaf115 {
        @NormativeRef {
            'standard' = "ISO/IEC 9899:2018";
            volume = "C17";
            clause = "Sec. 7.15 / 7.17 / 7.23 / 7.26 / 7.28";
            normType = "shall";}
        doc /* The stdlib library shall expose ISO C17 conversions, sorting, pseudorandom, and process exit APIs. */}

    requirement def <'POSIX-2024-C17-002-01'> IsoC17FunctionsLeaf01 {
        @NormativeRef {
            'standard' = "ISO/IEC 9899:2018";
            volume = "C17";
            clause = "Sec. 7.22.3.1 / 7.22.4.7 / 7.27.2.5";
            normType = "shall";}
        doc /* The stdlib core shall implement overflow-safe integer parsing, sorting, searching, and multibyte conversions. */}

    requirement def <'POSIX-2024-C17-002-02'> IsoC17FunctionsLeaf02 {
        @NormativeRef {
            'standard' = "ISO/IEC 9899:2018";
            volume = "C17";
            clause = "Sec. 7.22.3.1 / 7.22.4.7 / 7.27.2.5";
            normType = "shall";}
        doc /* The user allocator shall enforce alignment guards, magic sentinels, and double-free rejection safely. */}

    requirement def <'POSIX-2024-C17-002-03'> IsoC17FunctionsLeaf03 {
        @NormativeRef {
            'standard' = "ISO/IEC 9899:2018";
            volume = "C17";
            clause = "Sec. 7.22.3.1 / 7.22.4.7 / 7.27.2.5";
            normType = "shall";}
        doc /* The malloc frontend shall expose thread-safe C17 allocation, reallocation, and aligned-alloc interfaces. */}

    requirement def <'POSIX-2024-C17-002-04'> IsoC17FunctionsLeaf04 {
        @NormativeRef {
            'standard' = "ISO/IEC 9899:2018";
            volume = "C17";
            clause = "Sec. 7.22.1.3 / 7.22.5";
            normType = "shall";}
        doc /* The float parser shall convert decimal and hexadecimal floating-point strings with overflow and underflow detection. */}

    requirement def <'POSIX-2024-C17-002-05'> IsoC17FunctionsLeaf05 {
        @NormativeRef {
            'standard' = "ISO/IEC 9899:2018";
            volume = "C17";
            clause = "Sec. 7.22.1.3 / 7.22.5";
            normType = "shall";}
        doc /* The sort-and-multibyte module shall execute bounded quicksort, binary search, and UTF-8 character decoding safely. */}

    requirement def <'POSIX-2024-STR-001-01'> BoundedStringAndMemoryApisLeaf01 {
        @NormativeRef {
            'standard' = "IEEE Std 1003.1-2024";
            volume = "XSH";
            clause = "Sec. 3";
            normType = "shall";}
        doc /* The string core shall implement bounded string, memory, token, and error-formatting routines safely. */}

    requirement def <'POSIX-2024-STR-001-02'> BoundedStringAndMemoryApisLeaf02 {
        @NormativeRef {
            'standard' = "IEEE Std 1003.1-2024";
            volume = "XSH";
            clause = "Sec. 3";
            normType = "shall";}
        doc /* The iconv core shall transcode UTF-8, ASCII, and ISO-8859-1 byte streams with bounds checks. */}

    requirement def <'POSIX-2024-STR-001-03'> BoundedStringAndMemoryApisLeaf03 {
        @NormativeRef {
            'standard' = "IEEE Std 1003.1-2024";
            volume = "XSH";
            clause = "Sec. 3";
            normType = "shall";}
        doc /* The locale core shall manage POSIX locale categories, numeric formatting, and character classification tables. */}

    requirement def <'POSIX-2024-STR-001-04'> BoundedStringAndMemoryApisLeaf04 {
        @NormativeRef {
            'standard' = "IEEE Std 1003.1-2024";
            volume = "XSH";
            clause = "Sec. 3";
            normType = "shall";}
        doc /* The pattern core shall evaluate fnmatch globs and POSIX regular expressions within fixed recursion bounds. */}

    requirement def <'POSIX-2024-STR-001-05'> BoundedStringAndMemoryApisLeaf05 {
        @NormativeRef {
            'standard' = "IEEE Std 1003.1-2024";
            volume = "XSH";
            clause = "Sec. 3";
            normType = "shall";}
        doc /* The search core shall implement bounded hash tables, binary trees, and linear search helpers. */}

    requirement def <'POSIX-2024-STR-001-06'> BoundedStringAndMemoryApisLeaf06 {
        @NormativeRef {
            'standard' = "IEEE Std 1003.1-2024";
            volume = "XSH";
            clause = "Sec. 3";
            normType = "shall";}
        doc /* The syslog core shall format log priorities, facility codes, and bounded diagnostic messages safely. */}

    requirement def <'POSIX-2024-STR-001-07'> BoundedStringAndMemoryApisLeaf07 {
        @NormativeRef {
            'standard' = "IEEE Std 1003.1-2024";
            volume = "XSH";
            clause = "Sec. 3";
            normType = "shall";}
        doc /* The time-and-path core shall format calendar timestamps and normalise canonical pathnames without overflow. */}

    requirement def <'POSIX-2024-STR-001-08'> BoundedStringAndMemoryApisLeaf08 {
        @NormativeRef {
            'standard' = "IEEE Std 1003.1-2024";
            volume = "XSH";
            clause = "Sec. 3";
            normType = "shall";}
        doc /* The wordexp core shall expand shell words, quotes, and parameters within bounded output buffers. */}

    requirement def <'POSIX-2024-STR-001-09'> BoundedStringAndMemoryApisLeaf09 {
        @NormativeRef {
            'standard' = "IEEE Std 1003.1-2024";
            volume = "XSH";
            clause = "Sec. 3";
            normType = "shall";}
        doc /* The printf-scanf core shall parse format specifiers and render bounded numeric and string outputs. */}

    requirement def <'POSIX-2024-STR-001-10'> BoundedStringAndMemoryApisLeaf10 {
        @NormativeRef {
            'standard' = "IEEE Std 1003.1-2024";
            volume = "XSH";
            clause = "Sec. 3";
            normType = "shall";}
        doc /* The stdio core shall manage buffered stream positions, ungetc slots, and error flags safely. */}

    requirement def <'POSIX-2024-STR-001-11'> BoundedStringAndMemoryApisLeaf11 {
        @NormativeRef {
            'standard' = "IEEE Std 1003.1-2024";
            volume = "XSH";
            clause = "Sec. 3";
            normType = "shall";}
        doc /* The iconv wrapper shall expose POSIX iconv_open, iconv, and iconv_close entry points safely. */}

    requirement def <'POSIX-2024-STR-001-12'> BoundedStringAndMemoryApisLeaf12 {
        @NormativeRef {
            'standard' = "IEEE Std 1003.1-2024";
            volume = "XSH";
            clause = "Sec. 3";
            normType = "shall";}
        doc /* The locale wrapper shall expose setlocale, newlocale, uselocale, and gettext entry points safely. */}

    requirement def <'POSIX-2024-STR-001-13'> BoundedStringAndMemoryApisLeaf13 {
        @NormativeRef {
            'standard' = "IEEE Std 1003.1-2024";
            volume = "XSH";
            clause = "Sec. 3";
            normType = "shall";}
        doc /* The search wrapper shall expose POSIX hcreate, tsearch, lsearch, and qsort_r entry points. */}

    requirement def <'POSIX-2024-STR-001-14'> BoundedStringAndMemoryApisLeaf14 {
        @NormativeRef {
            'standard' = "IEEE Std 1003.1-2024";
            volume = "XSH";
            clause = "Sec. 3";
            normType = "shall";}
        doc /* The syslog wrapper shall expose openlog, syslog, setlogmask, and closelog over system IPC. */}

    requirement def <'POSIX-2024-STR-001-15'> BoundedStringAndMemoryApisLeaf15 {
        @NormativeRef {
            'standard' = "IEEE Std 1003.1-2024";
            volume = "XSH";
            clause = "Sec. 3";
            normType = "shall";}
        doc /* The wordexp wrapper shall expose wordexp and wordfree using bounded heap allocations safely. */}

    requirement def <'POSIX-2024-STR-001-16'> BoundedStringAndMemoryApisLeaf16 {
        @NormativeRef {
            'standard' = "IEEE Std 1003.1-2024";
            volume = "XSH";
            clause = "Sec. 3";
            normType = "shall";}
        doc /* The stdio wrapper shall expose thread-safe POSIX FILE streams, formatting, and temporary-file interfaces. */}

    requirement def <'POSIX-2024-STR-001-17'> BoundedStringAndMemoryApisLeaf17 {
        @NormativeRef {
            'standard' = "IEEE Std 1003.1-2024";
            volume = "XSH";
            clause = "Sec. 3";
            normType = "shall";}
        doc /* The string wrapper shall expose ISO C17 and POSIX string, memory, and strerror interfaces. */}

    requirement def <'POSIX-2024-STR-001-18'> BoundedStringAndMemoryApisLeaf18 {
        @NormativeRef {
            'standard' = "IEEE Std 1003.1-2024";
            volume = "XSH";
            clause = "Sec. 3";
            normType = "shall";}
        doc /* The regex compiler shall translate basic and extended regular expressions into bounded automaton graphs. */}

    requirement def <'POSIX-2024-STR-001-19'> BoundedStringAndMemoryApisLeaf19 {
        @NormativeRef {
            'standard' = "IEEE Std 1003.1-2024";
            volume = "XSH";
            clause = "Sec. 3";
            normType = "shall";}
        doc /* The regex executor shall evaluate compiled expressions and record subexpression offsets within bounded recursion depth. */}

    requirement def <'POSIX-2024-STR-001-20'> BoundedStringAndMemoryApisLeaf20 {
        @NormativeRef {
            'standard' = "IEEE Std 1003.1-2024";
            volume = "XSH";
            clause = "Sec. 3";
            normType = "shall";}
        doc /* The format parser shall decode conversion flags, field widths, and precisions without integer overflow. */}

    requirement def <'POSIX-2024-STR-001-21'> BoundedStringAndMemoryApisLeaf21 {
        @NormativeRef {
            'standard' = "IEEE Std 1003.1-2024";
            volume = "XSH";
            clause = "Sec. 3";
            normType = "shall";}
        doc /* The scanf engine shall scan formatted text, character sets, and numeric fields within input bounds. */}

    requirement def <'POSIX-2024-STR-001-22'> BoundedStringAndMemoryApisLeaf22 {
        @NormativeRef {
            'standard' = "IEEE Std 1003.1-2024";
            volume = "XSH";
            clause = "Sec. 3";
            normType = "shall";}
        doc /* The memory-stream module shall manage bounded fmemopen and open_memstream buffers without out-of-bounds writes. */}

    requirement def <'POSIX-2024-STR-001-23'> BoundedStringAndMemoryApisLeaf23 {
        @NormativeRef {
            'standard' = "IEEE Std 1003.1-2024";
            volume = "XSH";
            clause = "Sec. 3";
            normType = "shall";}
        doc /* The token-and-error module shall execute re-entrant string tokenisation, byte-buffer operations, and error-string lookup. */}

    requirement def <'POSIX-2024-STR-001-24'> BoundedStringAndMemoryApisLeaf24 {
        @NormativeRef {
            'standard' = "IEEE Std 1003.1-2024";
            volume = "XSH";
            clause = "Sec. 3";
            normType = "shall";}
        doc /* The pathname helper shall normalise dot segments, extract directory prefixes, and resolve basenames within buffer bounds. */}

    requirement def <'POSIX-2024-FD-001-01'> CloseOnForkFlagsLeaf01 {
        @NormativeRef {
            'standard' = "IEEE Std 1003.1-2024";
            volume = "XSH";
            clause = "Sec. 2.5.1";
            normType = "shall";}
        doc /* The descriptor table shall enforce atomic FD_CLOEXEC, FD_CLOFORK, and bounded slot allocation. */}

    requirement def <'POSIX-2024-FD-001-02'> CloseOnForkFlagsLeaf02 {
        @NormativeRef {
            'standard' = "IEEE Std 1003.1-2024";
            volume = "XSH";
            clause = "Sec. 2.5.1";
            normType = "shall";}
        doc /* The filesystem client shall marshal open, dup, fcntl, stat, and directory IPC calls safely. */}

    requirement def <'POSIX-2024-FD-001-03'> CloseOnForkFlagsLeaf03 {
        @NormativeRef {
            'standard' = "IEEE Std 1003.1-2024";
            volume = "XSH";
            clause = "Sec. 2.5.1";
            normType = "shall";}
        doc /* The mount-entry client shall parse static mount table entries into caller-supplied buffers safely. */}

    requirement def <'POSIX-2024-FD-001-04'> CloseOnForkFlagsLeaf04 {
        @NormativeRef {
            'standard' = "IEEE Std 1003.1-2024";
            volume = "XSH";
            clause = "Sec. 2.5.1";
            normType = "shall";}
        doc /* The process client shall marshal fork, exec, wait, credential, and rlimit syscalls safely. */}

    requirement def <'POSIX-2024-FD-001-05'> CloseOnForkFlagsLeaf05 {
        @NormativeRef {
            'standard' = "IEEE Std 1003.1-2024";
            volume = "XSH";
            clause = "Sec. 2.5.1";
            normType = "shall";}
        doc /* The terminal client shall marshal termios, pseudoterminal, and ioctl requests over POSIX IPC. */}

    requirement def <'POSIX-2024-FD-002-01'> AtomicFdCreationApisLeaf01 {
        @NormativeRef {
            'standard' = "IEEE Std 1003.1-2024";
            volume = "XSH";
            clause = "pipe / dup / accept / mkstemp / socket";
            normType = "shall";}
        doc /* The POSIX server shall enforce FD_CLOFORK filtering atomically during process fork duplication. */}

    requirement def <'POSIX-2024-FD-002-02'> AtomicFdCreationApisLeaf02 {
        @NormativeRef {
            'standard' = "IEEE Std 1003.1-2024";
            volume = "XSH";
            clause = "pipe / dup / accept / mkstemp / socket";
            normType = "shall";}
        doc /* The spawn client shall apply file actions and spawn attributes before executing child images. */}

    requirement def <'POSIX-2024-FS-001-01'> Issue8FsSpawnAndDevctlApisLeaf01 {
        @NormativeRef {
            'standard' = "IEEE Std 1003.1-2024";
            volume = "XSH";
            clause = "close / posix_getdents / posix_spawn_file_actions_addchdir / posix_devctl";
            normType = "shall";}
        doc /* The spawn core shall store bounded posix_spawn file actions and scheduling attributes safely. */}

    requirement def <'POSIX-2024-FS-001-02'> Issue8FsSpawnAndDevctlApisLeaf02 {
        @NormativeRef {
            'standard' = "IEEE Std 1003.1-2024";
            volume = "XSH";
            clause = "close / posix_getdents / posix_spawn_file_actions_addchdir / posix_devctl";
            normType = "shall";}
        doc /* The ftw core shall track bounded directory-walk depth and visited inode pairs without cycles. */}

    requirement def <'POSIX-2024-FS-001-03'> Issue8FsSpawnAndDevctlApisLeaf03 {
        @NormativeRef {
            'standard' = "IEEE Std 1003.1-2024";
            volume = "XSH";
            clause = "close / posix_getdents / posix_spawn_file_actions_addchdir / posix_devctl";
            normType = "shall";}
        doc /* The ftw wrapper shall traverse directory trees and invoke user callbacks per POSIX nftw. */}

    requirement def <'POSIX-2024-FS-001-04'> Issue8FsSpawnAndDevctlApisLeaf04 {
        @NormativeRef {
            'standard' = "IEEE Std 1003.1-2024";
            volume = "XSH";
            clause = "close / posix_getdents / posix_spawn_file_actions_addchdir / posix_devctl";
            normType = "shall";}
        doc /* The miscellaneous POSIX wrapper shall expose sysconf, pathconf, getentropy, and uname safely. */}

    requirement def <'POSIX-2024-FS-001-05'> Issue8FsSpawnAndDevctlApisLeaf05 {
        @NormativeRef {
            'standard' = "IEEE Std 1003.1-2024";
            volume = "XSH";
            clause = "close / posix_getdents / posix_spawn_file_actions_addchdir / posix_devctl";
            normType = "shall";}
        doc /* The message-queue wrapper shall marshal POSIX mq_open, mq_send, and mq_receive IPC calls. */}

    requirement def <'POSIX-2024-FS-001-06'> Issue8FsSpawnAndDevctlApisLeaf06 {
        @NormativeRef {
            'standard' = "IEEE Std 1003.1-2024";
            volume = "XSH";
            clause = "close / posix_getdents / posix_spawn_file_actions_addchdir / posix_devctl";
            normType = "shall";}
        doc /* The time and System V wrapper shall marshal clocks, timers, shm, sem, and msg syscalls. */}

    requirement def <'POSIX-2024-FS-001-07'> Issue8FsSpawnAndDevctlApisLeaf07 {
        @NormativeRef {
            'standard' = "IEEE Std 1003.1-2024";
            volume = "XSH";
            clause = "close / posix_getdents / posix_spawn_file_actions_addchdir / posix_devctl";
            normType = "shall";}
        doc /* The utility wrapper shall expose getopt, glob, regex, and fnmatch interfaces safely. */}

    requirement def <'POSIX-2024-SYNC-001-01'> ClockWaitSyncApisLeaf01 {
        @NormativeRef {
            'standard' = "IEEE Std 1003.1-2024";
            volume = "XSH";
            clause = "pthread_cond_clockwait / sem_clockwait / mq_clockreceive";
            normType = "shall";}
        doc /* The synchronisation core shall enforce mutex, condvar, rwlock, barrier, and clockwait timeout invariants. */}

    requirement def <'POSIX-2024-SYNC-001-02'> ClockWaitSyncApisLeaf02 {
        @NormativeRef {
            'standard' = "IEEE Std 1003.1-2024";
            volume = "XSH";
            clause = "pthread_cond_clockwait / sem_clockwait / mq_clockreceive";
            normType = "shall";}
        doc /* The libc runtime core shall manage atexit handlers, environment storage, and TLS layout safely. */}

    requirement def <'POSIX-2024-SYNC-001-03'> ClockWaitSyncApisLeaf03 {
        @NormativeRef {
            'standard' = "IEEE Std 1003.1-2024";
            volume = "XSH";
            clause = "pthread_cond_clockwait / sem_clockwait / mq_clockreceive";
            normType = "shall";}
        doc /* The asynchronous I/O module shall execute POSIX aio_read, aio_write, and aio_suspend requests safely. */}

    requirement def <'POSIX-2024-SYNC-001-04'> ClockWaitSyncApisLeaf04 {
        @NormativeRef {
            'standard' = "IEEE Std 1003.1-2024";
            volume = "XSH";
            clause = "pthread_cond_clockwait / sem_clockwait / mq_clockreceive";
            normType = "shall";}
        doc /* The pthread library shall implement threads, mutexes, condvars, rwlocks, and futex clockwait safely. */}

    requirement def <'POSIX-2024-SEC-001-01'> GetentropyCsprngLeaf01 {
        @NormativeRef {
            'standard' = "IEEE Std 1003.1-2024";
            volume = "XSH";
            clause = "getentropy";
            normType = "shall";}
        doc /* The kernel bootstrap shall seed the CSPRNG from boot entropy before starting userspace servers. */}

    requirement def <'POSIX-2024-SEC-001-02'> GetentropyCsprngLeaf02 {
        @NormativeRef {
            'standard' = "IEEE Std 1003.1-2024";
            volume = "XSH";
            clause = "getentropy";
            normType = "shall";}
        doc /* The entropy module shall generate ChaCha20 random bytes and enforce the 256-byte getentropy cap. */}

    requirement def <'POSIX-2024-SIG-001-01'> SignalPollPtyAndLoaderApisLeaf01 {
        @NormativeRef {
            'standard' = "IEEE Std 1003.1-2024";
            volume = "XSH";
            clause = "sig2str / ppoll / ptsname / dladdr / realpath";
            normType = "shall";}
        doc /* The signal helper core shall validate signal numbers, sigset bitmasks, and sigaction flags safely. */}

    requirement def <'POSIX-2024-SIG-001-02'> SignalPollPtyAndLoaderApisLeaf02 {
        @NormativeRef {
            'standard' = "IEEE Std 1003.1-2024";
            volume = "XSH";
            clause = "sig2str / ppoll / ptsname / dladdr / realpath";
            normType = "shall";}
        doc /* The signal client shall marshal sigaction, sigprocmask, sigwait, and sigqueue syscalls safely. */}

    requirement def <'POSIX-2024-SH-001-02'> Issue8ShellComplianceLeaf02 {
        @NormativeRef {
            'standard' = "IEEE Std 1003.1-2024";
            volume = "XCU";
            clause = "Sec. 2.2.4 / set / read";
            normType = "shall";}
        doc /* The pattern core shall match shell globs and extended regular expressions within bounded stacks. */}

    requirement def <'POSIX-2024-SH-001-03'> Issue8ShellComplianceLeaf03 {
        @NormativeRef {
            'standard' = "IEEE Std 1003.1-2024";
            volume = "XCU";
            clause = "Sec. 2.2.4 / set / read";
            normType = "shall";}
        doc /* The wordexp core shall validate shell expansion syntax and enforce bounded word-vector limits. */}

    requirement def <'POSIX-2024-SH-001-04'> Issue8ShellComplianceLeaf04 {
        @NormativeRef {
            'standard' = "IEEE Std 1003.1-2024";
            volume = "XCU";
            clause = "Sec. 2.2.4 / set / read";
            normType = "shall";}
        doc /* Header wordexp.h shall declare wordexp_t, WRDE flags, and POSIX word-expansion prototypes. */}

    requirement def <'POSIX-2024-SH-001-05'> Issue8ShellComplianceLeaf05 {
        @NormativeRef {
            'standard' = "IEEE Std 1003.1-2024";
            volume = "XCU";
            clause = "Sec. 2.2.4 / set / read";
            normType = "shall";}
        doc /* The wordexp client shall execute bounded shell word expansion and release allocated vectors cleanly. */}

    requirement def <'POSIX-2024-REM-001-01'> RemovedIssue7InterfacesLeaf01 {
        @NormativeRef {
            'standard' = "IEEE Std 1003.1-2024";
            volume = "XSH";
            clause = "Sec. 1.7";
            normType = "shall";}
        doc /* Header `ftw.h` shall gate removed Issue 7 declarations under compatibility feature guards. */}

    requirement def <'POSIX-2024-REM-001-02'> RemovedIssue7InterfacesLeaf02 {
        @NormativeRef {
            'standard' = "IEEE Std 1003.1-2024";
            volume = "XSH";
            clause = "Sec. 1.7";
            normType = "shall";}
        doc /* Header `netdb.h` shall gate removed Issue 7 declarations under compatibility feature guards. */}

    requirement def <'POSIX-2024-REM-001-03'> RemovedIssue7InterfacesLeaf03 {
        @NormativeRef {
            'standard' = "IEEE Std 1003.1-2024";
            volume = "XSH";
            clause = "Sec. 1.7";
            normType = "shall";}
        doc /* Header `signal.h` shall gate removed Issue 7 declarations under compatibility feature guards. */}

    requirement def <'POSIX-2024-REM-001-04'> RemovedIssue7InterfacesLeaf04 {
        @NormativeRef {
            'standard' = "IEEE Std 1003.1-2024";
            volume = "XSH";
            clause = "Sec. 1.7";
            normType = "shall";}
        doc /* Header `stdlib.h` shall gate removed Issue 7 declarations under compatibility feature guards. */}

    requirement def <'POSIX-2024-REM-001-05'> RemovedIssue7InterfacesLeaf05 {
        @NormativeRef {
            'standard' = "IEEE Std 1003.1-2024";
            volume = "XSH";
            clause = "Sec. 1.7";
            normType = "shall";}
        doc /* Header `strings.h` shall gate removed Issue 7 declarations under compatibility feature guards. */}

    requirement def <'POSIX-2024-REM-001-06'> RemovedIssue7InterfacesLeaf06 {
        @NormativeRef {
            'standard' = "IEEE Std 1003.1-2024";
            volume = "XSH";
            clause = "Sec. 1.7";
            normType = "shall";}
        doc /* Header `sys/time.h` shall gate removed Issue 7 declarations under compatibility feature guards. */}

    requirement def <'POSIX-2024-REM-001-07'> RemovedIssue7InterfacesLeaf07 {
        @NormativeRef {
            'standard' = "IEEE Std 1003.1-2024";
            volume = "XSH";
            clause = "Sec. 1.7";
            normType = "shall";}
        doc /* Header `time.h` shall gate removed Issue 7 declarations under compatibility feature guards. */}

    requirement def <'POSIX-2024-REM-001-08'> RemovedIssue7InterfacesLeaf08 {
        @NormativeRef {
            'standard' = "IEEE Std 1003.1-2024";
            volume = "XSH";
            clause = "Sec. 1.7";
            normType = "shall";}
        doc /* Header `unistd.h` shall gate removed Issue 7 declarations under compatibility feature guards. */}

    requirement def <'POSIX-2024-REM-001-09'> RemovedIssue7InterfacesLeaf09 {
        @NormativeRef {
            'standard' = "IEEE Std 1003.1-2024";
            volume = "XSH";
            clause = "Sec. 1.7";
            normType = "shall";}
        doc /* Header `utime.h` shall gate removed Issue 7 declarations under compatibility feature guards. */}

    requirement def <'POSIX-2024-C17-001-01'> IsoC17HeadersLeaf01 {
        @NormativeRef {
            'standard' = "ISO/IEC 9899:2018";
            volume = "C17";
            clause = "Sec. 7";
            normType = "shall";}
        doc /* Header `assert.h` shall expose standard ISO C17 declarations safely. */}

    requirement def <'POSIX-2024-C17-001-02'> IsoC17HeadersLeaf02 {
        @NormativeRef {
            'standard' = "ISO/IEC 9899:2018";
            volume = "C17";
            clause = "Sec. 7";
            normType = "shall";}
        doc /* Header `complex.h` shall expose standard ISO C17 declarations safely. */}

    requirement def <'POSIX-2024-C17-001-03'> IsoC17HeadersLeaf03 {
        @NormativeRef {
            'standard' = "ISO/IEC 9899:2018";
            volume = "C17";
            clause = "Sec. 7";
            normType = "shall";}
        doc /* Header `ctype.h` shall expose standard ISO C17 declarations safely. */}

    requirement def <'POSIX-2024-C17-001-04'> IsoC17HeadersLeaf04 {
        @NormativeRef {
            'standard' = "ISO/IEC 9899:2018";
            volume = "C17";
            clause = "Sec. 7";
            normType = "shall";}
        doc /* Header `errno.h` shall expose standard ISO C17 declarations safely. */}

    requirement def <'POSIX-2024-C17-001-05'> IsoC17HeadersLeaf05 {
        @NormativeRef {
            'standard' = "ISO/IEC 9899:2018";
            volume = "C17";
            clause = "Sec. 7";
            normType = "shall";}
        doc /* Header `fenv.h` shall expose standard ISO C17 declarations safely. */}

    requirement def <'POSIX-2024-C17-001-06'> IsoC17HeadersLeaf06 {
        @NormativeRef {
            'standard' = "ISO/IEC 9899:2018";
            volume = "C17";
            clause = "Sec. 7";
            normType = "shall";}
        doc /* Header `inttypes.h` shall expose standard ISO C17 declarations safely. */}

    requirement def <'POSIX-2024-C17-001-07'> IsoC17HeadersLeaf07 {
        @NormativeRef {
            'standard' = "ISO/IEC 9899:2018";
            volume = "C17";
            clause = "Sec. 7";
            normType = "shall";}
        doc /* Header `limits.h` shall expose standard ISO C17 declarations safely. */}

    requirement def <'POSIX-2024-C17-001-08'> IsoC17HeadersLeaf08 {
        @NormativeRef {
            'standard' = "ISO/IEC 9899:2018";
            volume = "C17";
            clause = "Sec. 7";
            normType = "shall";}
        doc /* Header `locale.h` shall expose standard ISO C17 declarations safely. */}

    requirement def <'POSIX-2024-C17-001-09'> IsoC17HeadersLeaf09 {
        @NormativeRef {
            'standard' = "ISO/IEC 9899:2018";
            volume = "C17";
            clause = "Sec. 7";
            normType = "shall";}
        doc /* Header `math.h` shall expose standard ISO C17 declarations safely. */}

    requirement def <'POSIX-2024-C17-001-10'> IsoC17HeadersLeaf10 {
        @NormativeRef {
            'standard' = "ISO/IEC 9899:2018";
            volume = "C17";
            clause = "Sec. 7";
            normType = "shall";}
        doc /* Header `setjmp.h` shall expose standard ISO C17 declarations safely. */}

    requirement def <'POSIX-2024-C17-001-11'> IsoC17HeadersLeaf11 {
        @NormativeRef {
            'standard' = "ISO/IEC 9899:2018";
            volume = "C17";
            clause = "Sec. 7";
            normType = "shall";}
        doc /* Header `signal.h` shall expose standard ISO C17 declarations safely. */}

    requirement def <'POSIX-2024-C17-001-12'> IsoC17HeadersLeaf12 {
        @NormativeRef {
            'standard' = "ISO/IEC 9899:2018";
            volume = "C17";
            clause = "Sec. 7";
            normType = "shall";}
        doc /* Header `stdalign.h` shall expose standard ISO C17 declarations safely. */}

    requirement def <'POSIX-2024-C17-001-13'> IsoC17HeadersLeaf13 {
        @NormativeRef {
            'standard' = "ISO/IEC 9899:2018";
            volume = "C17";
            clause = "Sec. 7";
            normType = "shall";}
        doc /* Header `stdatomic.h` shall expose standard ISO C17 declarations safely. */}

    requirement def <'POSIX-2024-C17-001-14'> IsoC17HeadersLeaf14 {
        @NormativeRef {
            'standard' = "ISO/IEC 9899:2018";
            volume = "C17";
            clause = "Sec. 7";
            normType = "shall";}
        doc /* Header `stdio.h` shall expose standard ISO C17 declarations safely. */}

    requirement def <'POSIX-2024-C17-001-15'> IsoC17HeadersLeaf15 {
        @NormativeRef {
            'standard' = "ISO/IEC 9899:2018";
            volume = "C17";
            clause = "Sec. 7";
            normType = "shall";}
        doc /* Header `stdlib.h` shall expose standard ISO C17 declarations safely. */}

    requirement def <'POSIX-2024-C17-001-16'> IsoC17HeadersLeaf16 {
        @NormativeRef {
            'standard' = "ISO/IEC 9899:2018";
            volume = "C17";
            clause = "Sec. 7";
            normType = "shall";}
        doc /* Header `stdnoreturn.h` shall expose standard ISO C17 declarations safely. */}

    requirement def <'POSIX-2024-C17-001-17'> IsoC17HeadersLeaf17 {
        @NormativeRef {
            'standard' = "ISO/IEC 9899:2018";
            volume = "C17";
            clause = "Sec. 7";
            normType = "shall";}
        doc /* Header `string.h` shall expose standard ISO C17 declarations safely. */}

    requirement def <'POSIX-2024-C17-001-18'> IsoC17HeadersLeaf18 {
        @NormativeRef {
            'standard' = "ISO/IEC 9899:2018";
            volume = "C17";
            clause = "Sec. 7";
            normType = "shall";}
        doc /* Header `tgmath.h` shall expose standard ISO C17 declarations safely. */}

    requirement def <'POSIX-2024-C17-001-19'> IsoC17HeadersLeaf19 {
        @NormativeRef {
            'standard' = "ISO/IEC 9899:2018";
            volume = "C17";
            clause = "Sec. 7";
            normType = "shall";}
        doc /* Header `threads.h` shall expose standard ISO C17 declarations safely. */}

    requirement def <'POSIX-2024-C17-001-20'> IsoC17HeadersLeaf20 {
        @NormativeRef {
            'standard' = "ISO/IEC 9899:2018";
            volume = "C17";
            clause = "Sec. 7";
            normType = "shall";}
        doc /* Header `time.h` shall expose standard ISO C17 declarations safely. */}

    requirement def <'POSIX-2024-C17-001-21'> IsoC17HeadersLeaf21 {
        @NormativeRef {
            'standard' = "ISO/IEC 9899:2018";
            volume = "C17";
            clause = "Sec. 7";
            normType = "shall";}
        doc /* Header `uchar.h` shall expose standard ISO C17 declarations safely. */}

    requirement def <'POSIX-2024-C17-001-22'> IsoC17HeadersLeaf22 {
        @NormativeRef {
            'standard' = "ISO/IEC 9899:2018";
            volume = "C17";
            clause = "Sec. 7";
            normType = "shall";}
        doc /* Header `wchar.h` shall expose standard ISO C17 declarations safely. */}

    requirement def <'POSIX-2024-C17-001-23'> IsoC17HeadersLeaf23 {
        @NormativeRef {
            'standard' = "ISO/IEC 9899:2018";
            volume = "C17";
            clause = "Sec. 7";
            normType = "shall";}
        doc /* Header `wctype.h` shall expose standard ISO C17 declarations safely. */}

    requirement def <'POSIX-2024-XBD-001-01'> PosixXbdSystemHeadersLeaf01 {
        @NormativeRef {
            'standard' = "IEEE Std 1003.1-2024";
            volume = "XBD";
            clause = "Sec. 14";
            normType = "shall";}
        doc /* Header `aio.h` shall expose standard POSIX.1-2024 XBD declarations safely. */}

    requirement def <'POSIX-2024-XBD-001-02'> PosixXbdSystemHeadersLeaf02 {
        @NormativeRef {
            'standard' = "IEEE Std 1003.1-2024";
            volume = "XBD";
            clause = "Sec. 14";
            normType = "shall";}
        doc /* Header `arpa/inet.h` shall expose standard POSIX.1-2024 XBD declarations safely. */}

    requirement def <'POSIX-2024-XBD-001-03'> PosixXbdSystemHeadersLeaf03 {
        @NormativeRef {
            'standard' = "IEEE Std 1003.1-2024";
            volume = "XBD";
            clause = "Sec. 14";
            normType = "shall";}
        doc /* Header `cpio.h` shall expose standard POSIX.1-2024 XBD declarations safely. */}

    requirement def <'POSIX-2024-XBD-001-04'> PosixXbdSystemHeadersLeaf04 {
        @NormativeRef {
            'standard' = "IEEE Std 1003.1-2024";
            volume = "XBD";
            clause = "Sec. 14";
            normType = "shall";}
        doc /* Header `devctl.h` shall expose standard POSIX.1-2024 XBD declarations safely. */}

    requirement def <'POSIX-2024-XBD-001-05'> PosixXbdSystemHeadersLeaf05 {
        @NormativeRef {
            'standard' = "IEEE Std 1003.1-2024";
            volume = "XBD";
            clause = "Sec. 14";
            normType = "shall";}
        doc /* Header `dirent.h` shall expose standard POSIX.1-2024 XBD declarations safely. */}

    requirement def <'POSIX-2024-XBD-001-06'> PosixXbdSystemHeadersLeaf06 {
        @NormativeRef {
            'standard' = "IEEE Std 1003.1-2024";
            volume = "XBD";
            clause = "Sec. 14";
            normType = "shall";}
        doc /* Header `dlfcn.h` shall expose standard POSIX.1-2024 XBD declarations safely. */}

    requirement def <'POSIX-2024-XBD-001-07'> PosixXbdSystemHeadersLeaf07 {
        @NormativeRef {
            'standard' = "IEEE Std 1003.1-2024";
            volume = "XBD";
            clause = "Sec. 14";
            normType = "shall";}
        doc /* Header `endian.h` shall expose standard POSIX.1-2024 XBD declarations safely. */}

    requirement def <'POSIX-2024-XBD-001-08'> PosixXbdSystemHeadersLeaf08 {
        @NormativeRef {
            'standard' = "IEEE Std 1003.1-2024";
            volume = "XBD";
            clause = "Sec. 14";
            normType = "shall";}
        doc /* Header `fcntl.h` shall expose standard POSIX.1-2024 XBD declarations safely. */}

    requirement def <'POSIX-2024-XBD-001-09'> PosixXbdSystemHeadersLeaf09 {
        @NormativeRef {
            'standard' = "IEEE Std 1003.1-2024";
            volume = "XBD";
            clause = "Sec. 14";
            normType = "shall";}
        doc /* Header `fmtmsg.h` shall expose standard POSIX.1-2024 XBD declarations safely. */}

    requirement def <'POSIX-2024-XBD-001-10'> PosixXbdSystemHeadersLeaf10 {
        @NormativeRef {
            'standard' = "IEEE Std 1003.1-2024";
            volume = "XBD";
            clause = "Sec. 14";
            normType = "shall";}
        doc /* Header `fnmatch.h` shall expose standard POSIX.1-2024 XBD declarations safely. */}

    requirement def <'POSIX-2024-XBD-001-11'> PosixXbdSystemHeadersLeaf11 {
        @NormativeRef {
            'standard' = "IEEE Std 1003.1-2024";
            volume = "XBD";
            clause = "Sec. 14";
            normType = "shall";}
        doc /* Header `ftw.h` shall expose standard POSIX.1-2024 XBD declarations safely. */}

    requirement def <'POSIX-2024-XBD-001-12'> PosixXbdSystemHeadersLeaf12 {
        @NormativeRef {
            'standard' = "IEEE Std 1003.1-2024";
            volume = "XBD";
            clause = "Sec. 14";
            normType = "shall";}
        doc /* Header `glob.h` shall expose standard POSIX.1-2024 XBD declarations safely. */}

    requirement def <'POSIX-2024-XBD-001-13'> PosixXbdSystemHeadersLeaf13 {
        @NormativeRef {
            'standard' = "IEEE Std 1003.1-2024";
            volume = "XBD";
            clause = "Sec. 14";
            normType = "shall";}
        doc /* Header `grp.h` shall expose standard POSIX.1-2024 XBD declarations safely. */}

    requirement def <'POSIX-2024-XBD-001-14'> PosixXbdSystemHeadersLeaf14 {
        @NormativeRef {
            'standard' = "IEEE Std 1003.1-2024";
            volume = "XBD";
            clause = "Sec. 14";
            normType = "shall";}
        doc /* Header `iconv.h` shall expose standard POSIX.1-2024 XBD declarations safely. */}

    requirement def <'POSIX-2024-XBD-001-15'> PosixXbdSystemHeadersLeaf15 {
        @NormativeRef {
            'standard' = "IEEE Std 1003.1-2024";
            volume = "XBD";
            clause = "Sec. 14";
            normType = "shall";}
        doc /* Header `langinfo.h` shall expose standard POSIX.1-2024 XBD declarations safely. */}

    requirement def <'POSIX-2024-XBD-001-16'> PosixXbdSystemHeadersLeaf16 {
        @NormativeRef {
            'standard' = "IEEE Std 1003.1-2024";
            volume = "XBD";
            clause = "Sec. 14";
            normType = "shall";}
        doc /* Header `libgen.h` shall expose standard POSIX.1-2024 XBD declarations safely. */}

    requirement def <'POSIX-2024-XBD-001-17'> PosixXbdSystemHeadersLeaf17 {
        @NormativeRef {
            'standard' = "IEEE Std 1003.1-2024";
            volume = "XBD";
            clause = "Sec. 14";
            normType = "shall";}
        doc /* Header `libintl.h` shall expose standard POSIX.1-2024 XBD declarations safely. */}

    requirement def <'POSIX-2024-XBD-001-18'> PosixXbdSystemHeadersLeaf18 {
        @NormativeRef {
            'standard' = "IEEE Std 1003.1-2024";
            volume = "XBD";
            clause = "Sec. 14";
            normType = "shall";}
        doc /* Header `monetary.h` shall expose standard POSIX.1-2024 XBD declarations safely. */}

    requirement def <'POSIX-2024-XBD-001-19'> PosixXbdSystemHeadersLeaf19 {
        @NormativeRef {
            'standard' = "IEEE Std 1003.1-2024";
            volume = "XBD";
            clause = "Sec. 14";
            normType = "shall";}
        doc /* Header `mqueue.h` shall expose standard POSIX.1-2024 XBD declarations safely. */}

    requirement def <'POSIX-2024-XBD-001-20'> PosixXbdSystemHeadersLeaf20 {
        @NormativeRef {
            'standard' = "IEEE Std 1003.1-2024";
            volume = "XBD";
            clause = "Sec. 14";
            normType = "shall";}
        doc /* Header `net/if.h` shall expose standard POSIX.1-2024 XBD declarations safely. */}

    requirement def <'POSIX-2024-XBD-001-21'> PosixXbdSystemHeadersLeaf21 {
        @NormativeRef {
            'standard' = "IEEE Std 1003.1-2024";
            volume = "XBD";
            clause = "Sec. 14";
            normType = "shall";}
        doc /* Header `netdb.h` shall expose standard POSIX.1-2024 XBD declarations safely. */}

    requirement def <'POSIX-2024-XBD-001-22'> PosixXbdSystemHeadersLeaf22 {
        @NormativeRef {
            'standard' = "IEEE Std 1003.1-2024";
            volume = "XBD";
            clause = "Sec. 14";
            normType = "shall";}
        doc /* Header `netinet/in.h` shall expose standard POSIX.1-2024 XBD declarations safely. */}

    requirement def <'POSIX-2024-XBD-001-23'> PosixXbdSystemHeadersLeaf23 {
        @NormativeRef {
            'standard' = "IEEE Std 1003.1-2024";
            volume = "XBD";
            clause = "Sec. 14";
            normType = "shall";}
        doc /* Header `netinet/tcp.h` shall expose standard POSIX.1-2024 XBD declarations safely. */}

    requirement def <'POSIX-2024-XBD-001-24'> PosixXbdSystemHeadersLeaf24 {
        @NormativeRef {
            'standard' = "IEEE Std 1003.1-2024";
            volume = "XBD";
            clause = "Sec. 14";
            normType = "shall";}
        doc /* Header `nl_types.h` shall expose standard POSIX.1-2024 XBD declarations safely. */}

    requirement def <'POSIX-2024-XBD-001-25'> PosixXbdSystemHeadersLeaf25 {
        @NormativeRef {
            'standard' = "IEEE Std 1003.1-2024";
            volume = "XBD";
            clause = "Sec. 14";
            normType = "shall";}
        doc /* Header `poll.h` shall expose standard POSIX.1-2024 XBD declarations safely. */}

    requirement def <'POSIX-2024-XBD-001-26'> PosixXbdSystemHeadersLeaf26 {
        @NormativeRef {
            'standard' = "IEEE Std 1003.1-2024";
            volume = "XBD";
            clause = "Sec. 14";
            normType = "shall";}
        doc /* Header `pthread.h` shall expose standard POSIX.1-2024 XBD declarations safely. */}

    requirement def <'POSIX-2024-XBD-001-27'> PosixXbdSystemHeadersLeaf27 {
        @NormativeRef {
            'standard' = "IEEE Std 1003.1-2024";
            volume = "XBD";
            clause = "Sec. 14";
            normType = "shall";}
        doc /* Header `pwd.h` shall expose standard POSIX.1-2024 XBD declarations safely. */}

    requirement def <'POSIX-2024-XBD-001-28'> PosixXbdSystemHeadersLeaf28 {
        @NormativeRef {
            'standard' = "IEEE Std 1003.1-2024";
            volume = "XBD";
            clause = "Sec. 14";
            normType = "shall";}
        doc /* Header `regex.h` shall expose standard POSIX.1-2024 XBD declarations safely. */}

    requirement def <'POSIX-2024-XBD-001-29'> PosixXbdSystemHeadersLeaf29 {
        @NormativeRef {
            'standard' = "IEEE Std 1003.1-2024";
            volume = "XBD";
            clause = "Sec. 14";
            normType = "shall";}
        doc /* Header `sched.h` shall expose standard POSIX.1-2024 XBD declarations safely. */}

    requirement def <'POSIX-2024-XBD-001-30'> PosixXbdSystemHeadersLeaf30 {
        @NormativeRef {
            'standard' = "IEEE Std 1003.1-2024";
            volume = "XBD";
            clause = "Sec. 14";
            normType = "shall";}
        doc /* Header `search.h` shall expose standard POSIX.1-2024 XBD declarations safely. */}

    requirement def <'POSIX-2024-XBD-001-31'> PosixXbdSystemHeadersLeaf31 {
        @NormativeRef {
            'standard' = "IEEE Std 1003.1-2024";
            volume = "XBD";
            clause = "Sec. 14";
            normType = "shall";}
        doc /* Header `semaphore.h` shall expose standard POSIX.1-2024 XBD declarations safely. */}

    requirement def <'POSIX-2024-XBD-001-32'> PosixXbdSystemHeadersLeaf32 {
        @NormativeRef {
            'standard' = "IEEE Std 1003.1-2024";
            volume = "XBD";
            clause = "Sec. 14";
            normType = "shall";}
        doc /* Header `spawn.h` shall expose standard POSIX.1-2024 XBD declarations safely. */}

    requirement def <'POSIX-2024-XBD-001-33'> PosixXbdSystemHeadersLeaf33 {
        @NormativeRef {
            'standard' = "IEEE Std 1003.1-2024";
            volume = "XBD";
            clause = "Sec. 14";
            normType = "shall";}
        doc /* Header `strings.h` shall expose standard POSIX.1-2024 XBD declarations safely. */}

    requirement def <'POSIX-2024-XBD-001-34'> PosixXbdSystemHeadersLeaf34 {
        @NormativeRef {
            'standard' = "IEEE Std 1003.1-2024";
            volume = "XBD";
            clause = "Sec. 14";
            normType = "shall";}
        doc /* Header `sys/ipc.h` shall expose standard POSIX.1-2024 XBD declarations safely. */}

    requirement def <'POSIX-2024-XBD-001-35'> PosixXbdSystemHeadersLeaf35 {
        @NormativeRef {
            'standard' = "IEEE Std 1003.1-2024";
            volume = "XBD";
            clause = "Sec. 14";
            normType = "shall";}
        doc /* Header `sys/mman.h` shall expose standard POSIX.1-2024 XBD declarations and `madvise` compatibility constants safely. */}

    requirement def <'POSIX-2024-XBD-001-36'> PosixXbdSystemHeadersLeaf36 {
        @NormativeRef {
            'standard' = "IEEE Std 1003.1-2024";
            volume = "XBD";
            clause = "Sec. 14";
            normType = "shall";}
        doc /* Header `sys/msg.h` shall expose standard POSIX.1-2024 XBD declarations safely. */}

    requirement def <'POSIX-2024-XBD-001-37'> PosixXbdSystemHeadersLeaf37 {
        @NormativeRef {
            'standard' = "IEEE Std 1003.1-2024";
            volume = "XBD";
            clause = "Sec. 14";
            normType = "shall";}
        doc /* Header `sys/resource.h` shall expose standard POSIX.1-2024 XBD declarations safely. */}

    requirement def <'POSIX-2024-XBD-001-38'> PosixXbdSystemHeadersLeaf38 {
        @NormativeRef {
            'standard' = "IEEE Std 1003.1-2024";
            volume = "XBD";
            clause = "Sec. 14";
            normType = "shall";}
        doc /* Header `sys/select.h` shall expose standard POSIX.1-2024 XBD declarations safely. */}

    requirement def <'POSIX-2024-XBD-001-39'> PosixXbdSystemHeadersLeaf39 {
        @NormativeRef {
            'standard' = "IEEE Std 1003.1-2024";
            volume = "XBD";
            clause = "Sec. 14";
            normType = "shall";}
        doc /* Header `sys/sem.h` shall expose standard POSIX.1-2024 XBD declarations safely. */}

    requirement def <'POSIX-2024-XBD-001-40'> PosixXbdSystemHeadersLeaf40 {
        @NormativeRef {
            'standard' = "IEEE Std 1003.1-2024";
            volume = "XBD";
            clause = "Sec. 14";
            normType = "shall";}
        doc /* Header `sys/shm.h` shall expose standard POSIX.1-2024 XBD declarations safely. */}

    requirement def <'POSIX-2024-XBD-001-41'> PosixXbdSystemHeadersLeaf41 {
        @NormativeRef {
            'standard' = "IEEE Std 1003.1-2024";
            volume = "XBD";
            clause = "Sec. 14";
            normType = "shall";}
        doc /* Header `sys/socket.h` shall expose standard POSIX.1-2024 XBD declarations safely. */}

    requirement def <'POSIX-2024-XBD-001-42'> PosixXbdSystemHeadersLeaf42 {
        @NormativeRef {
            'standard' = "IEEE Std 1003.1-2024";
            volume = "XBD";
            clause = "Sec. 14";
            normType = "shall";}
        doc /* Header `sys/stat.h` shall expose standard POSIX.1-2024 XBD declarations safely. */}

    requirement def <'POSIX-2024-XBD-001-43'> PosixXbdSystemHeadersLeaf43 {
        @NormativeRef {
            'standard' = "IEEE Std 1003.1-2024";
            volume = "XBD";
            clause = "Sec. 14";
            normType = "shall";}
        doc /* Header `sys/statvfs.h` shall expose standard POSIX.1-2024 XBD declarations safely. */}

    requirement def <'POSIX-2024-XBD-001-44'> PosixXbdSystemHeadersLeaf44 {
        @NormativeRef {
            'standard' = "IEEE Std 1003.1-2024";
            volume = "XBD";
            clause = "Sec. 14";
            normType = "shall";}
        doc /* Header `sys/time.h` shall expose standard POSIX.1-2024 XBD declarations safely. */}

    requirement def <'POSIX-2024-XBD-001-45'> PosixXbdSystemHeadersLeaf45 {
        @NormativeRef {
            'standard' = "IEEE Std 1003.1-2024";
            volume = "XBD";
            clause = "Sec. 14";
            normType = "shall";}
        doc /* Header `sys/times.h` shall expose standard POSIX.1-2024 XBD declarations safely. */}

    requirement def <'POSIX-2024-XBD-001-46'> PosixXbdSystemHeadersLeaf46 {
        @NormativeRef {
            'standard' = "IEEE Std 1003.1-2024";
            volume = "XBD";
            clause = "Sec. 14";
            normType = "shall";}
        doc /* Header `sys/types.h` shall expose standard POSIX.1-2024 XBD declarations safely. */}

    requirement def <'POSIX-2024-XBD-001-47'> PosixXbdSystemHeadersLeaf47 {
        @NormativeRef {
            'standard' = "IEEE Std 1003.1-2024";
            volume = "XBD";
            clause = "Sec. 14";
            normType = "shall";}
        doc /* Header `sys/uio.h` shall expose standard POSIX.1-2024 XBD declarations safely. */}

    requirement def <'POSIX-2024-XBD-001-48'> PosixXbdSystemHeadersLeaf48 {
        @NormativeRef {
            'standard' = "IEEE Std 1003.1-2024";
            volume = "XBD";
            clause = "Sec. 14";
            normType = "shall";}
        doc /* Header `sys/un.h` shall expose standard POSIX.1-2024 XBD declarations safely. */}

    requirement def <'POSIX-2024-XBD-001-49'> PosixXbdSystemHeadersLeaf49 {
        @NormativeRef {
            'standard' = "IEEE Std 1003.1-2024";
            volume = "XBD";
            clause = "Sec. 14";
            normType = "shall";}
        doc /* Header `sys/utsname.h` shall expose standard POSIX.1-2024 XBD declarations safely. */}

    requirement def <'POSIX-2024-XBD-001-50'> PosixXbdSystemHeadersLeaf50 {
        @NormativeRef {
            'standard' = "IEEE Std 1003.1-2024";
            volume = "XBD";
            clause = "Sec. 14";
            normType = "shall";}
        doc /* Header `sys/wait.h` shall expose standard POSIX.1-2024 XBD declarations safely. */}

    requirement def <'POSIX-2024-XBD-001-51'> PosixXbdSystemHeadersLeaf51 {
        @NormativeRef {
            'standard' = "IEEE Std 1003.1-2024";
            volume = "XBD";
            clause = "Sec. 14";
            normType = "shall";}
        doc /* Header `syslog.h` shall expose standard POSIX.1-2024 XBD declarations safely. */}

    requirement def <'POSIX-2024-XBD-001-52'> PosixXbdSystemHeadersLeaf52 {
        @NormativeRef {
            'standard' = "IEEE Std 1003.1-2024";
            volume = "XBD";
            clause = "Sec. 14";
            normType = "shall";}
        doc /* Header `tar.h` shall expose standard POSIX.1-2024 XBD declarations safely. */}

    requirement def <'POSIX-2024-XBD-001-53'> PosixXbdSystemHeadersLeaf53 {
        @NormativeRef {
            'standard' = "IEEE Std 1003.1-2024";
            volume = "XBD";
            clause = "Sec. 14";
            normType = "shall";}
        doc /* Header `termios.h` shall expose standard POSIX.1-2024 XBD declarations safely. */}

    requirement def <'POSIX-2024-XBD-001-54'> PosixXbdSystemHeadersLeaf54 {
        @NormativeRef {
            'standard' = "IEEE Std 1003.1-2024";
            volume = "XBD";
            clause = "Sec. 14";
            normType = "shall";}
        doc /* Header `unistd.h` shall expose standard POSIX.1-2024 XBD declarations safely. */}

    requirement def <'POSIX-2024-XBD-001-55'> PosixXbdSystemHeadersLeaf55 {
        @NormativeRef {
            'standard' = "IEEE Std 1003.1-2024";
            volume = "XBD";
            clause = "Sec. 14";
            normType = "shall";}
        doc /* Header `utmpx.h` shall expose standard POSIX.1-2024 XBD declarations safely. */}

    requirement def <'POSIX-2024-XBD-001-56'> PosixXbdSystemHeadersLeaf56 {
        @NormativeRef {
            'standard' = "IEEE Std 1003.1-2024";
            volume = "XBD";
            clause = "Sec. 14";
            normType = "shall";}
        doc /* Header `wordexp.h` shall expose standard POSIX.1-2024 XBD declarations safely. */}

    requirement def <'VICTORIOS-LIBC-EXT-001-01'> CompatibilityExtensionHeadersLeaf01 {
        @NormativeRef {
            'standard' = "VICTORIOS-ABI";
            volume = "Libc Extensions";
            clause = "GNU/BSD Compatibility Headers";
            normType = "shall";}
        doc /* Header `alloca.h` shall expose compatibility extension declarations cleanly. */}

    requirement def <'VICTORIOS-LIBC-EXT-001-02'> CompatibilityExtensionHeadersLeaf02 {
        @NormativeRef {
            'standard' = "VICTORIOS-ABI";
            volume = "Libc Extensions";
            clause = "GNU/BSD Compatibility Headers";
            normType = "shall";}
        doc /* Header `byteswap.h` shall expose compatibility extension declarations cleanly. */}

    requirement def <'VICTORIOS-LIBC-EXT-001-03'> CompatibilityExtensionHeadersLeaf03 {
        @NormativeRef {
            'standard' = "VICTORIOS-ABI";
            volume = "Libc Extensions";
            clause = "GNU/BSD Compatibility Headers";
            normType = "shall";}
        doc /* Header `features.h` shall expose compatibility extension declarations cleanly. */}

    requirement def <'VICTORIOS-LIBC-EXT-001-04'> CompatibilityExtensionHeadersLeaf04 {
        @NormativeRef {
            'standard' = "VICTORIOS-ABI";
            volume = "Libc Extensions";
            clause = "GNU/BSD Compatibility Headers";
            normType = "shall";}
        doc /* Header `getopt.h` shall expose compatibility extension declarations cleanly. */}

    requirement def <'VICTORIOS-LIBC-EXT-001-05'> CompatibilityExtensionHeadersLeaf05 {
        @NormativeRef {
            'standard' = "VICTORIOS-ABI";
            volume = "Libc Extensions";
            clause = "GNU/BSD Compatibility Headers";
            normType = "shall";}
        doc /* Header `malloc.h` shall expose compatibility extension declarations cleanly. */}

    requirement def <'VICTORIOS-LIBC-EXT-001-06'> CompatibilityExtensionHeadersLeaf06 {
        @NormativeRef {
            'standard' = "VICTORIOS-ABI";
            volume = "Libc Extensions";
            clause = "GNU/BSD Compatibility Headers";
            normType = "shall";}
        doc /* Header `mntent.h` shall expose compatibility extension declarations cleanly. */}

    requirement def <'VICTORIOS-LIBC-EXT-001-07'> CompatibilityExtensionHeadersLeaf07 {
        @NormativeRef {
            'standard' = "VICTORIOS-ABI";
            volume = "Libc Extensions";
            clause = "GNU/BSD Compatibility Headers";
            normType = "shall";}
        doc /* Header `netinet/ip.h` shall expose compatibility extension declarations cleanly. */}

    requirement def <'VICTORIOS-LIBC-EXT-001-08'> CompatibilityExtensionHeadersLeaf08 {
        @NormativeRef {
            'standard' = "VICTORIOS-ABI";
            volume = "Libc Extensions";
            clause = "GNU/BSD Compatibility Headers";
            normType = "shall";}
        doc /* Header `netinet/ip_icmp.h` shall expose compatibility extension declarations cleanly. */}

    requirement def <'VICTORIOS-LIBC-EXT-001-09'> CompatibilityExtensionHeadersLeaf09 {
        @NormativeRef {
            'standard' = "VICTORIOS-ABI";
            volume = "Libc Extensions";
            clause = "GNU/BSD Compatibility Headers";
            normType = "shall";}
        doc /* Header `paths.h` shall expose compatibility extension declarations cleanly. */}

    requirement def <'VICTORIOS-LIBC-EXT-001-10'> CompatibilityExtensionHeadersLeaf10 {
        @NormativeRef {
            'standard' = "VICTORIOS-ABI";
            volume = "Libc Extensions";
            clause = "GNU/BSD Compatibility Headers";
            normType = "shall";}
        doc /* Header `pty.h` shall expose compatibility extension declarations cleanly. */}

    requirement def <'VICTORIOS-LIBC-EXT-001-11'> CompatibilityExtensionHeadersLeaf11 {
        @NormativeRef {
            'standard' = "VICTORIOS-ABI";
            volume = "Libc Extensions";
            clause = "GNU/BSD Compatibility Headers";
            normType = "shall";}
        doc /* Header `resolv.h` shall expose compatibility extension declarations cleanly. */}

    requirement def <'VICTORIOS-LIBC-EXT-001-12'> CompatibilityExtensionHeadersLeaf12 {
        @NormativeRef {
            'standard' = "VICTORIOS-ABI";
            volume = "Libc Extensions";
            clause = "GNU/BSD Compatibility Headers";
            normType = "shall";}
        doc /* Header `sys/ioctl.h` shall expose compatibility extension declarations cleanly. */}

    requirement def <'VICTORIOS-LIBC-EXT-001-13'> CompatibilityExtensionHeadersLeaf13 {
        @NormativeRef {
            'standard' = "VICTORIOS-ABI";
            volume = "Libc Extensions";
            clause = "GNU/BSD Compatibility Headers";
            normType = "shall";}
        doc /* Header `sys/param.h` shall expose compatibility extension declarations cleanly. */}

    requirement def <'VICTORIOS-LIBC-EXT-001-14'> CompatibilityExtensionHeadersLeaf14 {
        @NormativeRef {
            'standard' = "VICTORIOS-ABI";
            volume = "Libc Extensions";
            clause = "GNU/BSD Compatibility Headers";
            normType = "shall";}
        doc /* Header `sys/poll.h` shall expose compatibility extension declarations cleanly. */}

    requirement def <'VICTORIOS-LIBC-EXT-001-15'> CompatibilityExtensionHeadersLeaf15 {
        @NormativeRef {
            'standard' = "VICTORIOS-ABI";
            volume = "Libc Extensions";
            clause = "GNU/BSD Compatibility Headers";
            normType = "shall";}
        doc /* Header `sys/statfs.h` shall expose compatibility extension declarations cleanly. */}

    requirement def <'VICTORIOS-LIBC-EXT-001-16'> CompatibilityExtensionHeadersLeaf16 {
        @NormativeRef {
            'standard' = "VICTORIOS-ABI";
            volume = "Libc Extensions";
            clause = "GNU/BSD Compatibility Headers";
            normType = "shall";}
        doc /* Header `sys/syscall.h` shall expose compatibility extension declarations cleanly. */}

    requirement def <'VICTORIOS-LIBC-EXT-001-17'> CompatibilityExtensionHeadersLeaf17 {
        @NormativeRef {
            'standard' = "VICTORIOS-ABI";
            volume = "Libc Extensions";
            clause = "GNU/BSD Compatibility Headers";
            normType = "shall";}
        doc /* Header `sys/sysinfo.h` shall expose compatibility extension declarations cleanly. */}

    requirement def <'VICTORIOS-LIBC-EXT-001-18'> CompatibilityExtensionHeadersLeaf18 {
        @NormativeRef {
            'standard' = "VICTORIOS-ABI";
            volume = "Libc Extensions";
            clause = "GNU/BSD Compatibility Headers";
            normType = "shall";}
        doc /* Header `sys/sysmacros.h` shall expose compatibility extension declarations cleanly. */}

    requirement def <'VICTORIOS-LIBC-EXT-001-19'> CompatibilityExtensionHeadersLeaf19 {
        @NormativeRef {
            'standard' = "VICTORIOS-ABI";
            volume = "Libc Extensions";
            clause = "GNU/BSD Compatibility Headers";
            normType = "shall";}
        doc /* Header `sys/ttydefaults.h` shall expose compatibility extension declarations cleanly. */}

    requirement def <'VICTORIOS-LIBC-EXT-001-20'> CompatibilityExtensionHeadersLeaf20 {
        @NormativeRef {
            'standard' = "VICTORIOS-ABI";
            volume = "Libc Extensions";
            clause = "GNU/BSD Compatibility Headers";
            normType = "shall";}
        doc /* Header `sys/vfs.h` shall expose compatibility extension declarations cleanly. */}

    requirement def <'POSIX-2024-FD-002-03'> AtomicFdCreationApisLeaf03 {
        @NormativeRef {
            'standard' = "IEEE Std 1003.1-2024";
            volume = "XSH";
            clause = "dup / dup3";
            normType = "shall";
        }
        doc /* The descriptor table shall apply close-on-exec and close-on-fork flags atomically during dup3. */
    }

    requirement def <'POSIX-2024-STR-001-25'> BoundedStringAndMemoryApisLeaf25 {
        @NormativeRef {
            'standard' = "IEEE Std 1003.1-2024";
            volume = "XSH";
            clause = "catopen / catgets / gettext / nl_langinfo";
            normType = "shall";
        }
        doc /* The locale-catalogue unit shall execute catopen, catgets, gettext, and nl_langinfo queries within active locales. */
    }

    requirement def <'POSIX-2024-STR-001-26'> BoundedStringAndMemoryApisLeaf26 {
        @NormativeRef {
            'standard' = "IEEE Std 1003.1-2024";
            volume = "XSH";
            clause = "wctype / towctrans / wcscoll";
            normType = "shall";
        }
        doc /* The wide-character locale unit shall execute classification, case conversion, and collation entrypoints safely. */
    }

    requirement def <'POSIX-2024-C17-001-116'> IsoC17HeadersLeaf116 {
        @NormativeRef {
            'standard' = "IEEE Std 1003.1-2024";
            volume = "XSH";
            clause = "math.h exp / log / pow";
            normType = "shall";
        }
        doc /* The exponential math unit shall compute exp, log, pow, and root functions with IEEE-754 special-value handling. */
    }

    requirement def <'POSIX-2024-C17-001-117'> IsoC17HeadersLeaf117 {
        @NormativeRef {
            'standard' = "IEEE Std 1003.1-2024";
            volume = "XSH";
            clause = "math.h sin / cos / tan";
            normType = "shall";
        }
        doc /* The trigonometric math unit shall compute sine, cosine, tangent, and inverse-trigonometric functions with range reduction. */
    }

    requirement def <'POSIX-2024-C17-001-118'> IsoC17HeadersLeaf118 {
        @NormativeRef {
            'standard' = "IEEE Std 1003.1-2024";
            volume = "XSH";
            clause = "math.h hyperbolic / erf / gamma";
            normType = "shall";
        }
        doc /* The special-function math unit shall compute hyperbolic, error-function, and gamma approximations within bounded precision. */
    }

    requirement def <'POSIX-2024-C17-001-119'> IsoC17HeadersLeaf119 {
        @NormativeRef {
            'standard' = "IEEE Std 1003.1-2024";
            volume = "XSH";
            clause = "math.h float entrypoints";
            normType = "shall";
        }
        doc /* The single-precision math unit shall expose C17 float transcendental, rounding, and remainder entrypoints. */
    }

    requirement def <'POSIX-2024-C17-001-120'> IsoC17HeadersLeaf120 {
        @NormativeRef {
            'standard' = "IEEE Std 1003.1-2024";
            volume = "XSH";
            clause = "math.h long double entrypoints";
            normType = "shall";
        }
        doc /* The extended-precision math unit shall expose C17 long-double transcendental, rounding, and classification entrypoints. */
    }

    requirement def <'POSIX-2024-C17-001-121'> IsoC17HeadersLeaf121 {
        @NormativeRef {
            'standard' = "IEEE Std 1003.1-2024";
            volume = "XSH";
            clause = "complex.h";
            normType = "shall";
        }
        doc /* The complex math unit shall compute C17 complex arithmetic, exponential, and trigonometric functions. */
    }

    requirement def <'POSIX-2024-FD-001-06'> CloseOnForkFlagsLeaf06 {
        @NormativeRef {
            'standard' = "IEEE Std 1003.1-2024";
            volume = "XSH";
            clause = "stat / chmod / chown / utimensat";
            normType = "shall";
        }
        doc /* The file-metadata unit shall marshal stat, permission, ownership, and nanosecond timestamp requests safely. */
    }

    requirement def <'POSIX-2024-FD-001-07'> CloseOnForkFlagsLeaf07 {
        @NormativeRef {
            'standard' = "IEEE Std 1003.1-2024";
            volume = "XSH";
            clause = "opendir / readdir / rename / symlink";
            normType = "shall";
        }
        doc /* The directory-link unit shall execute directory streams, entry creation, rename, and symbolic-link wrappers. */
    }

    requirement def <'POSIX-2024-FD-001-08'> CloseOnForkFlagsLeaf08 {
        @NormativeRef {
            'standard' = "IEEE Std 1003.1-2024";
            volume = "XSH";
            clause = "poll / select / mmap / mprotect";
            normType = "shall";
        }
        doc /* The multiplexing-and-mapping unit shall marshal poll, select, mmap, munmap, and mprotect system calls. */
    }

    requirement def <'POSIX-2024-FD-001-09'> CloseOnForkFlagsLeaf09 {
        @NormativeRef {
            'standard' = "IEEE Std 1003.1-2024";
            volume = "XSH";
            clause = "glob / mkstemp / realpath";
            normType = "shall";
        }
        doc /* The pathname-utility unit shall execute glob expansion, secure temporary-file creation, and canonical path resolution. */
    }

    requirement def <'POSIX-2024-FD-001-10'> CloseOnForkFlagsLeaf10 {
        @NormativeRef {
            'standard' = "IEEE Std 1003.1-2024";
            volume = "XSH";
            clause = "setpgid / setsid / getuid / getrlimit";
            normType = "shall";
        }
        doc /* The process-identity unit shall marshal process-group, session, credential, and resource-limit IPC calls. */
    }

    requirement def <'POSIX-2024-FD-001-11'> CloseOnForkFlagsLeaf11 {
        @NormativeRef {
            'standard' = "IEEE Std 1003.1-2024";
            volume = "XSH";
            clause = "system / popen / pclose / execvp";
            normType = "shall";
        }
        doc /* The command-execution unit shall implement system, popen, pclose, and PATH-resolved exec wrappers. */
    }

    requirement def <'POSIX-2024-FS-001-08'> Issue8FsSpawnAndDevctlApisLeaf08 {
        @NormativeRef {
            'standard' = "IEEE Std 1003.1-2024";
            volume = "XSH";
            clause = "mq_send / mq_receive / mq_notify";
            normType = "shall";
        }
        doc /* The message-queue transfer unit shall marshal timed and untimed POSIX queue send, receive, and notification calls. */
    }

    requirement def <'POSIX-2024-FS-001-09'> Issue8FsSpawnAndDevctlApisLeaf09 {
        @NormativeRef {
            'standard' = "IEEE Std 1003.1-2024";
            volume = "XSH";
            clause = "localtime_r / strftime / strptime";
            normType = "shall";
        }
        doc /* The calendar-time unit shall expose thread-safe broken-down time, strftime, and strptime C library entrypoints. */
    }

    requirement def <'POSIX-2024-FS-001-10'> Issue8FsSpawnAndDevctlApisLeaf10 {
        @NormativeRef {
            'standard' = "IEEE Std 1003.1-2024";
            volume = "XSH";
            clause = "shmget / semget / msgget / ftok";
            normType = "shall";
        }
        doc /* The System V wrapper unit shall marshal shared-memory, semaphore, message-queue, and ftok IPC requests. */
    }

    requirement def <'POSIX-2024-FS-001-11'> Issue8FsSpawnAndDevctlApisLeaf11 {
        @NormativeRef {
            'standard' = "IEEE Std 1003.1-2024";
            volume = "XSH";
            clause = "getpwnam_r / getgrnam_r / getutxent";
            normType = "shall";
        }
        doc /* The account-database unit shall parse passwd, group, and utmpx records through re-entrant C interfaces. */
    }

    requirement def <'POSIX-2024-SIG-001-03'> SignalPollPtyAndLoaderApisLeaf03 {
        @NormativeRef {
            'standard' = "IEEE Std 1003.1-2024";
            volume = "XSH";
            clause = "sigsetops / sigtimedwait / sigqueue / sig2str";
            normType = "shall";
        }
        doc /* The signal-set unit shall manipulate sigset bitmasks and marshal sigtimedwait, sigqueue, and sig2str operations. */
    }

    requirement def <'POSIX-2024-SYNC-001-05'> ClockWaitSyncApisLeaf05 {
        @NormativeRef {
            'standard' = "IEEE Std 1003.1-2024";
            volume = "XSH";
            clause = "pthread_mutex / pthread_cond / pthread_once";
            normType = "shall";
        }
        doc /* The mutex-and-condition unit shall execute futex-backed mutexes, condition variables, and one-time initialisation routines. */
    }

    requirement def <'POSIX-2024-SYNC-001-06'> ClockWaitSyncApisLeaf06 {
        @NormativeRef {
            'standard' = "IEEE Std 1003.1-2024";
            volume = "XSH";
            clause = "pthread_rwlock / pthread_barrier / pthread_spin";
            normType = "shall";
        }
        doc /* The reader-writer synchronisation unit shall execute rwlocks, barriers, and spinlocks without data races. */
    }

    requirement def <'POSIX-2024-SYNC-001-07'> ClockWaitSyncApisLeaf07 {
        @NormativeRef {
            'standard' = "IEEE Std 1003.1-2024";
            volume = "XSH";
            clause = "sem_open / thrd_create";
            normType = "shall";
        }
        doc /* The semaphore-and-C17-thread unit shall implement POSIX semaphores and ISO C17 threads atop futex primitives. */
    }
}
