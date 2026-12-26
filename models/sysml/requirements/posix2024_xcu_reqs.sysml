package VictoriosPosix2024XcuRequirements {
    doc /* Detailed per-utility IEEE Std 1003.1-2024 (XCU) requirements for all 88 sovereign base utilities. */
    private import VictoriosNormativeRef::*;

    requirement def <'POSIX-2024-XCU-AWK'> XcuAwkUtility {
        @NormativeRef {
            'standard' = "IEEE Std 1003.1-2024";
            volume = "XCU";
            clause = "awk";
            normType = "shall";
        }
        doc /* The awk utility shall execute pattern-action programs over input records split into bounded fields. */
    }

    requirement def <'POSIX-2024-XCU-BASENAME'> XcuBasenameUtility {
        @NormativeRef {
            'standard' = "IEEE Std 1003.1-2024";
            volume = "XCU";
            clause = "basename";
            normType = "shall";
        }
        doc /* The basename utility shall return the non-directory portion of a pathname string with optional suffix removal. */
    }

    requirement def <'POSIX-2024-XCU-BC'> XcuBcUtility {
        @NormativeRef {
            'standard' = "IEEE Std 1003.1-2024";
            volume = "XCU";
            clause = "bc";
            normType = "shall";
        }
        doc /* The bc utility shall evaluate arbitrary-precision or bounded integer arithmetic expressions from files or stdin. */
    }

    requirement def <'POSIX-2024-XCU-CAT'> XcuCatUtility {
        @NormativeRef {
            'standard' = "IEEE Std 1003.1-2024";
            volume = "XCU";
            clause = "cat";
            normType = "shall";
        }
        doc /* The cat utility shall concatenate and write files sequentially to standard output. */
    }

    requirement def <'POSIX-2024-XCU-CHGRP'> XcuChgrpUtility {
        @NormativeRef {
            'standard' = "IEEE Std 1003.1-2024";
            volume = "XCU";
            clause = "chgrp";
            normType = "shall";
        }
        doc /* The chgrp utility shall change the group ownership of specified files and directories. */
    }

    requirement def <'POSIX-2024-XCU-CHMOD'> XcuChmodUtility {
        @NormativeRef {
            'standard' = "IEEE Std 1003.1-2024";
            volume = "XCU";
            clause = "chmod";
            normType = "shall";
        }
        doc /* The chmod utility shall change file mode permission bits using octal or symbolic specifications. */
    }

    requirement def <'POSIX-2024-XCU-CHOWN'> XcuChownUtility {
        @NormativeRef {
            'standard' = "IEEE Std 1003.1-2024";
            volume = "XCU";
            clause = "chown";
            normType = "shall";
        }
        doc /* The chown utility shall change the user and optional group ownership of specified files. */
    }

    requirement def <'POSIX-2024-XCU-CKSUM'> XcuCksumUtility {
        @NormativeRef {
            'standard' = "IEEE Std 1003.1-2024";
            volume = "XCU";
            clause = "cksum";
            normType = "shall";
        }
        doc /* The cksum utility shall compute and write IEEE Std 1003.1 CRC-32 checksum and octet count for each input file. */
    }

    requirement def <'POSIX-2024-XCU-CMP'> XcuCmpUtility {
        @NormativeRef {
            'standard' = "IEEE Std 1003.1-2024";
            volume = "XCU";
            clause = "cmp";
            normType = "shall";
        }
        doc /* The cmp utility shall compare two files byte by byte and report the first difference or all differences. */
    }

    requirement def <'POSIX-2024-XCU-COMM'> XcuCommUtility {
        @NormativeRef {
            'standard' = "IEEE Std 1003.1-2024";
            volume = "XCU";
            clause = "comm";
            normType = "shall";
        }
        doc /* The comm utility shall select or reject lines common to two lexically sorted files. */
    }

    requirement def <'POSIX-2024-XCU-CP'> XcuCpUtility {
        @NormativeRef {
            'standard' = "IEEE Std 1003.1-2024";
            volume = "XCU";
            clause = "cp";
            normType = "shall";
        }
        doc /* The cp utility shall copy files and directory hierarchies from source operands to a destination path. */
    }

    requirement def <'POSIX-2024-XCU-CUT'> XcuCutUtility {
        @NormativeRef {
            'standard' = "IEEE Std 1003.1-2024";
            volume = "XCU";
            clause = "cut";
            normType = "shall";
        }
        doc /* The cut utility shall extract selected byte, character, or delimited field ranges from each input line. */
    }

    requirement def <'POSIX-2024-XCU-DATE'> XcuDateUtility {
        @NormativeRef {
            'standard' = "IEEE Std 1003.1-2024";
            volume = "XCU";
            clause = "date";
            normType = "shall";
        }
        doc /* The date utility shall write the current system date and time using default or strftime format strings. */
    }

    requirement def <'POSIX-2024-XCU-DD'> XcuDdUtility {
        @NormativeRef {
            'standard' = "IEEE Std 1003.1-2024";
            volume = "XCU";
            clause = "dd";
            normType = "shall";
        }
        doc /* The dd utility shall convert and copy a file using explicit block sizes, offsets, and counts. */
    }

    requirement def <'POSIX-2024-XCU-DF'> XcuDfUtility {
        @NormativeRef {
            'standard' = "IEEE Std 1003.1-2024";
            volume = "XCU";
            clause = "df";
            normType = "shall";
        }
        doc /* The df utility shall report free and used space for mounted filesystems. */
    }

    requirement def <'POSIX-2024-XCU-DIFF'> XcuDiffUtility {
        @NormativeRef {
            'standard' = "IEEE Std 1003.1-2024";
            volume = "XCU";
            clause = "diff";
            normType = "shall";
        }
        doc /* The diff utility shall compare two text files line by line and emit edit instructions or unified hunks. */
    }

    requirement def <'POSIX-2024-XCU-DIRNAME'> XcuDirnameUtility {
        @NormativeRef {
            'standard' = "IEEE Std 1003.1-2024";
            volume = "XCU";
            clause = "dirname";
            normType = "shall";
        }
        doc /* The dirname utility shall return the directory prefix portion of a pathname string. */
    }

    requirement def <'POSIX-2024-XCU-DU'> XcuDuUtility {
        @NormativeRef {
            'standard' = "IEEE Std 1003.1-2024";
            volume = "XCU";
            clause = "du";
            normType = "shall";
        }
        doc /* The du utility shall estimate file space usage recursively for files and directories. */
    }

    requirement def <'POSIX-2024-XCU-ECHO'> XcuEchoUtility {
        @NormativeRef {
            'standard' = "IEEE Std 1003.1-2024";
            volume = "XCU";
            clause = "echo";
            normType = "shall";
        }
        doc /* The echo utility shall write space-separated string arguments followed by a newline to standard output. */
    }

    requirement def <'POSIX-2024-XCU-ED'> XcuEdUtility {
        @NormativeRef {
            'standard' = "IEEE Std 1003.1-2024";
            volume = "XCU";
            clause = "ed";
            normType = "shall";
        }
        doc /* The ed utility shall provide the standard POSIX line-oriented interactive text editor. */
    }

    requirement def <'POSIX-2024-XCU-ENV'> XcuEnvUtility {
        @NormativeRef {
            'standard' = "IEEE Std 1003.1-2024";
            volume = "XCU";
            clause = "env";
            normType = "shall";
        }
        doc /* The env utility shall set the environment for a command invocation or print the current environment. */
    }

    requirement def <'POSIX-2024-XCU-EXPAND'> XcuExpandUtility {
        @NormativeRef {
            'standard' = "IEEE Std 1003.1-2024";
            volume = "XCU";
            clause = "expand";
            normType = "shall";
        }
        doc /* The expand utility shall convert horizontal tab characters into spaces according to configured tab stops. */
    }

    requirement def <'POSIX-2024-XCU-EXPR'> XcuExprUtility {
        @NormativeRef {
            'standard' = "IEEE Std 1003.1-2024";
            volume = "XCU";
            clause = "expr";
            normType = "shall";
        }
        doc /* The expr utility shall evaluate arithmetic, comparison, logical, and pattern-matching expressions from arguments. */
    }

    requirement def <'POSIX-2024-XCU-FALSE'> XcuFalseUtility {
        @NormativeRef {
            'standard' = "IEEE Std 1003.1-2024";
            volume = "XCU";
            clause = "false";
            normType = "shall";
        }
        doc /* The false utility shall return a non-zero (unsuccessful) exit status unconditionally. */
    }

    requirement def <'POSIX-2024-XCU-FILE'> XcuFileUtility {
        @NormativeRef {
            'standard' = "IEEE Std 1003.1-2024";
            volume = "XCU";
            clause = "file";
            normType = "shall";
        }
        doc /* The file utility shall determine and report the type of each specified file operand. */
    }

    requirement def <'POSIX-2024-XCU-FIND'> XcuFindUtility {
        @NormativeRef {
            'standard' = "IEEE Std 1003.1-2024";
            volume = "XCU";
            clause = "find";
            normType = "shall";
        }
        doc /* The find utility shall walk directory hierarchies and evaluate predicate expressions on each entry. */
    }

    requirement def <'POSIX-2024-XCU-FOLD'> XcuFoldUtility {
        @NormativeRef {
            'standard' = "IEEE Std 1003.1-2024";
            volume = "XCU";
            clause = "fold";
            normType = "shall";
        }
        doc /* The fold utility shall wrap input lines so no output line exceeds the specified column width. */
    }

    requirement def <'POSIX-2024-XCU-GENCAT'> XcuGencatUtility {
        @NormativeRef {
            'standard' = "IEEE Std 1003.1-2024";
            volume = "XCU";
            clause = "gencat";
            normType = "shall";
        }
        doc /* The gencat utility shall compile POSIX message catalogue source files into a formatted catalogue file readable by catopen and catgets. */
    }

    requirement def <'POSIX-2024-XCU-GETCONF'> XcuGetconfUtility {
        @NormativeRef {
            'standard' = "IEEE Std 1003.1-2024";
            volume = "XCU";
            clause = "getconf";
            normType = "shall";
        }
        doc /* The getconf utility shall write POSIX.1-2024 system, string, and pathname configuration values to standard output. */
    }

    requirement def <'POSIX-2024-XCU-GETTEXT'> XcuGettextUtility {
        @NormativeRef {
            'standard' = "IEEE Std 1003.1-2024";
            volume = "XCU";
            clause = "gettext";
            normType = "shall";
        }
        doc /* The gettext utility shall retrieve and print a localized message string via the libintl interface. */
    }

    requirement def <'POSIX-2024-XCU-GREP'> XcuGrepUtility {
        @NormativeRef {
            'standard' = "IEEE Std 1003.1-2024";
            volume = "XCU";
            clause = "grep";
            normType = "shall";
        }
        doc /* The grep utility shall search input files for lines matching a regular expression or fixed string pattern. */
    }

    requirement def <'POSIX-2024-XCU-HEAD'> XcuHeadUtility {
        @NormativeRef {
            'standard' = "IEEE Std 1003.1-2024";
            volume = "XCU";
            clause = "head";
            normType = "shall";
        }
        doc /* The head utility shall copy the first N lines of each input file to standard output. */
    }

    requirement def <'POSIX-2024-XCU-ICONV'> XcuIconvUtility {
        @NormativeRef {
            'standard' = "IEEE Std 1003.1-2024";
            volume = "XCU";
            clause = "iconv";
            normType = "shall";
        }
        doc /* The iconv utility shall convert character encoding of input files between supported codesets. */
    }

    requirement def <'POSIX-2024-XCU-ID'> XcuIdUtility {
        @NormativeRef {
            'standard' = "IEEE Std 1003.1-2024";
            volume = "XCU";
            clause = "id";
            normType = "shall";
        }
        doc /* The id utility shall implement its standard interface with bounded buffers. */
    }

    requirement def <'POSIX-2024-XCU-JOIN'> XcuJoinUtility {
        @NormativeRef {
            'standard' = "IEEE Std 1003.1-2024";
            volume = "XCU";
            clause = "join";
            normType = "shall";
        }
        doc /* The join utility shall perform a relational equijoin on two sorted text files using a specified field key. */
    }

    requirement def <'POSIX-2024-XCU-KILL'> XcuKillUtility {
        @NormativeRef {
            'standard' = "IEEE Std 1003.1-2024";
            volume = "XCU";
            clause = "kill";
            normType = "shall";
        }
        doc /* The kill utility shall send a signal to specified processes or list supported signal names. */
    }

    requirement def <'POSIX-2024-XCU-LINK'> XcuLinkUtility {
        @NormativeRef {
            'standard' = "IEEE Std 1003.1-2024";
            volume = "XCU";
            clause = "link";
            normType = "shall";
        }
        doc /* The link utility shall create a new hard link to an existing file via the link() system call. */
    }

    requirement def <'POSIX-2024-XCU-LN'> XcuLnUtility {
        @NormativeRef {
            'standard' = "IEEE Std 1003.1-2024";
            volume = "XCU";
            clause = "ln";
            normType = "shall";
        }
        doc /* The ln utility shall create hard or symbolic links between files. */
    }

    requirement def <'POSIX-2024-XCU-LOCALE'> XcuLocaleUtility {
        @NormativeRef {
            'standard' = "IEEE Std 1003.1-2024";
            volume = "XCU";
            clause = "locale";
            normType = "shall";
        }
        doc /* The locale utility shall write information about the current locale, available locales, or charmaps. */
    }

    requirement def <'POSIX-2024-XCU-LOCALEDEF'> XcuLocaledefUtility {
        @NormativeRef {
            'standard' = "IEEE Std 1003.1-2024";
            volume = "XCU";
            clause = "localedef";
            normType = "shall";
        }
        doc /* The localedef utility shall compile a locale definition source file and charmap into a VictoriOS locale artifact. */
    }

    requirement def <'POSIX-2024-XCU-LOGGER'> XcuLoggerUtility {
        @NormativeRef {
            'standard' = "IEEE Std 1003.1-2024";
            volume = "XCU";
            clause = "logger";
            normType = "shall";
        }
        doc /* The logger utility shall write a log message entry to the system log facility. */
    }

    requirement def <'POSIX-2024-XCU-LOGNAME'> XcuLognameUtility {
        @NormativeRef {
            'standard' = "IEEE Std 1003.1-2024";
            volume = "XCU";
            clause = "logname";
            normType = "shall";
        }
        doc /* The logname utility shall write the current user's login name to standard output. */
    }

    requirement def <'POSIX-2024-XCU-LP'> XcuLpUtility {
        @NormativeRef {
            'standard' = "IEEE Std 1003.1-2024";
            volume = "XCU";
            clause = "lp";
            normType = "shall";
        }
        doc /* The lp utility shall queue one or more files or stdin to the local print spooler under /var/spool/lp. */
    }

    requirement def <'POSIX-2024-XCU-LS'> XcuLsUtility {
        @NormativeRef {
            'standard' = "IEEE Std 1003.1-2024";
            volume = "XCU";
            clause = "ls";
            normType = "shall";
        }
        doc /* The ls utility shall list directory contents and file metadata. */
    }

    requirement def <'POSIX-2024-XCU-M4'> XcuM4Utility {
        @NormativeRef {
            'standard' = "IEEE Std 1003.1-2024";
            volume = "XCU";
            clause = "m4";
            normType = "shall";
        }
        doc /* The m4 utility shall perform POSIX macro expansion on input text files or stdin. */
    }

    requirement def <'POSIX-2024-XCU-MAN'> XcuManUtility {
        @NormativeRef {
            'standard' = "IEEE Std 1003.1-2024";
            volume = "XCU";
            clause = "man";
            normType = "shall";
        }
        doc /* The man utility shall locate, format, and display manual pages from the configured MANPATH. */
    }

    requirement def <'POSIX-2024-XCU-MKDIR'> XcuMkdirUtility {
        @NormativeRef {
            'standard' = "IEEE Std 1003.1-2024";
            volume = "XCU";
            clause = "mkdir";
            normType = "shall";
        }
        doc /* The mkdir utility shall create one or more directories with optional intermediate parents and permissions. */
    }

    requirement def <'POSIX-2024-XCU-MKFIFO'> XcuMkfifoUtility {
        @NormativeRef {
            'standard' = "IEEE Std 1003.1-2024";
            volume = "XCU";
            clause = "mkfifo";
            normType = "shall";
        }
        doc /* The mkfifo utility shall create named pipe (FIFO) special files. */
    }

    requirement def <'POSIX-2024-XCU-MORE'> XcuMoreUtility {
        @NormativeRef {
            'standard' = "IEEE Std 1003.1-2024";
            volume = "XCU";
            clause = "more";
            normType = "shall";
        }
        doc /* The more utility shall display text files or stdin one screenful at a time on terminal output. */
    }

    requirement def <'POSIX-2024-XCU-MV'> XcuMvUtility {
        @NormativeRef {
            'standard' = "IEEE Std 1003.1-2024";
            volume = "XCU";
            clause = "mv";
            normType = "shall";
        }
        doc /* The mv utility shall move or rename files and directories. */
    }

    requirement def <'POSIX-2024-XCU-NGETTEXT'> XcuNgettextUtility {
        @NormativeRef {
            'standard' = "IEEE Std 1003.1-2024";
            volume = "XCU";
            clause = "ngettext";
            normType = "shall";
        }
        doc /* The ngettext utility shall retrieve and print a singular or plural localized message via libintl. */
    }

    requirement def <'POSIX-2024-XCU-NOHUP'> XcuNohupUtility {
        @NormativeRef {
            'standard' = "IEEE Std 1003.1-2024";
            volume = "XCU";
            clause = "nohup";
            normType = "shall";
        }
        doc /* The nohup utility shall invoke a utility immune to hangup (SIGHUP) signals. */
    }

    requirement def <'POSIX-2024-XCU-NROFF'> XcuNroffUtility {
        @NormativeRef {
            'standard' = "VICTORIOS-DOC";
            volume = "Manual Formatter";
            clause = "mdoc / man roff subset";
            normType = "shall";
        }
        doc /* The nroff utility shall format FreeBSD mdoc(7) manual page sources into wrapped plain text for man(1). */
    }

    requirement def <'POSIX-2024-XCU-OD'> XcuOdUtility {
        @NormativeRef {
            'standard' = "IEEE Std 1003.1-2024";
            volume = "XCU";
            clause = "od";
            normType = "shall";
        }
        doc /* The od utility shall dump file contents in octal, decimal, hexadecimal, or character representations. */
    }

    requirement def <'POSIX-2024-XCU-PASTE'> XcuPasteUtility {
        @NormativeRef {
            'standard' = "IEEE Std 1003.1-2024";
            volume = "XCU";
            clause = "paste";
            normType = "shall";
        }
        doc /* The paste utility shall merge corresponding or subsequent lines of input files separated by delimiters. */
    }

    requirement def <'POSIX-2024-XCU-PATCH'> XcuPatchUtility {
        @NormativeRef {
            'standard' = "IEEE Std 1003.1-2024";
            volume = "XCU";
            clause = "patch";
            normType = "shall";
        }
        doc /* The patch utility shall apply unified diff patch hunks to target text files. */
    }

    requirement def <'POSIX-2024-XCU-PATHCHK'> XcuPathchkUtility {
        @NormativeRef {
            'standard' = "IEEE Std 1003.1-2024";
            volume = "XCU";
            clause = "pathchk";
            normType = "shall";
        }
        doc /* The pathchk utility shall check pathname validity and POSIX portability limits. */
    }

    requirement def <'POSIX-2024-XCU-PAX'> XcuPaxUtility {
        @NormativeRef {
            'standard' = "IEEE Std 1003.1-2024";
            volume = "XCU";
            clause = "pax";
            normType = "shall";
        }
        doc /* The pax utility shall read, write, list, and copy portable ustar and pax archives. */
    }

    requirement def <'POSIX-2024-XCU-PR'> XcuPrUtility {
        @NormativeRef {
            'standard' = "IEEE Std 1003.1-2024";
            volume = "XCU";
            clause = "pr";
            normType = "shall";
        }
        doc /* The pr utility shall format and paginate text files for printing with optional headers and columns. */
    }

    requirement def <'POSIX-2024-XCU-PRINTF'> XcuPrintfUtility {
        @NormativeRef {
            'standard' = "IEEE Std 1003.1-2024";
            volume = "XCU";
            clause = "printf";
            normType = "shall";
        }
        doc /* The printf utility shall format and write arguments according to a POSIX format string. */
    }

    requirement def <'POSIX-2024-XCU-PS'> XcuPsUtility {
        @NormativeRef {
            'standard' = "IEEE Std 1003.1-2024";
            volume = "XCU";
            clause = "ps";
            normType = "shall";
        }
        doc /* The ps utility shall report status snapshot of active processes. */
    }

    requirement def <'POSIX-2024-XCU-PWD'> XcuPwdUtility {
        @NormativeRef {
            'standard' = "IEEE Std 1003.1-2024";
            volume = "XCU";
            clause = "pwd";
            normType = "shall";
        }
        doc /* The pwd utility shall write the absolute pathname of the current working directory. */
    }

    requirement def <'POSIX-2024-XCU-READLINK'> XcuReadlinkUtility {
        @NormativeRef {
            'standard' = "IEEE Std 1003.1-2024";
            volume = "XCU";
            clause = "readlink";
            normType = "shall";
        }
        doc /* The readlink utility shall write the target pathname of a symbolic link to standard output. */
    }

    requirement def <'POSIX-2024-XCU-REALPATH'> XcuRealpathUtility {
        @NormativeRef {
            'standard' = "IEEE Std 1003.1-2024";
            volume = "XCU";
            clause = "realpath";
            normType = "shall";
        }
        doc /* The realpath utility shall resolve and print the canonical absolute pathname of each operand. */
    }

    requirement def <'POSIX-2024-XCU-RM'> XcuRmUtility {
        @NormativeRef {
            'standard' = "IEEE Std 1003.1-2024";
            volume = "XCU";
            clause = "rm";
            normType = "shall";
        }
        doc /* The rm utility shall remove directory entries and optionally recurse into directory hierarchies. */
    }

    requirement def <'POSIX-2024-XCU-RMDIR'> XcuRmdirUtility {
        @NormativeRef {
            'standard' = "IEEE Std 1003.1-2024";
            volume = "XCU";
            clause = "rmdir";
            normType = "shall";
        }
        doc /* The rmdir utility shall remove empty directories specified as operands. */
    }

    requirement def <'POSIX-2024-XCU-SED'> XcuSedUtility {
        @NormativeRef {
            'standard' = "IEEE Std 1003.1-2024";
            volume = "XCU";
            clause = "sed";
            normType = "shall";
        }
        doc /* The sed utility shall transform input text streams using line-oriented editing commands. */
    }

    requirement def <'POSIX-2024-XCU-SH'> XcuShUtility {
        @NormativeRef {
            'standard' = "IEEE Std 1003.1-2024";
            volume = "XCU";
            clause = "Sec. 2 / sh";
            normType = "shall";
        }
        doc /* The sh utility shall provide the sovereign POSIX.1-2024 (Issue 8) command interpreter shell. */
    }

    requirement def <'POSIX-2024-XCU-SLEEP'> XcuSleepUtility {
        @NormativeRef {
            'standard' = "IEEE Std 1003.1-2024";
            volume = "XCU";
            clause = "sleep";
            normType = "shall";
        }
        doc /* The sleep utility shall suspend execution for at least the specified interval in seconds. */
    }

    requirement def <'POSIX-2024-XCU-SORT'> XcuSortUtility {
        @NormativeRef {
            'standard' = "IEEE Std 1003.1-2024";
            volume = "XCU";
            clause = "sort";
            normType = "shall";
        }
        doc /* The sort utility shall sort, merge, or verify line ordering across one or more text files. */
    }

    requirement def <'POSIX-2024-XCU-SPLIT'> XcuSplitUtility {
        @NormativeRef {
            'standard' = "IEEE Std 1003.1-2024";
            volume = "XCU";
            clause = "split";
            normType = "shall";
        }
        doc /* The split utility shall split an input file into fixed-size line or byte output pieces. */
    }

    requirement def <'POSIX-2024-XCU-STTY'> XcuSttyUtility {
        @NormativeRef {
            'standard' = "IEEE Std 1003.1-2024";
            volume = "XCU";
            clause = "stty";
            normType = "shall";
        }
        doc /* The stty utility shall display or modify terminal line discipline settings via termios. */
    }

    requirement def <'POSIX-2024-XCU-TAIL'> XcuTailUtility {
        @NormativeRef {
            'standard' = "IEEE Std 1003.1-2024";
            volume = "XCU";
            clause = "tail";
            normType = "shall";
        }
        doc /* The tail utility shall copy the last lines or bytes of a file to standard output. */
    }

    requirement def <'POSIX-2024-XCU-TEE'> XcuTeeUtility {
        @NormativeRef {
            'standard' = "IEEE Std 1003.1-2024";
            volume = "XCU";
            clause = "tee";
            normType = "shall";
        }
        doc /* The tee utility shall duplicate standard input to standard output and zero or more output files. */
    }

    requirement def <'POSIX-2024-XCU-TEST'> XcuTestUtility {
        @NormativeRef {
            'standard' = "IEEE Std 1003.1-2024";
            volume = "XCU";
            clause = "test";
            normType = "shall";
        }
        doc /* The test utility shall evaluate file, string, integer, and logical conditional expressions (including '[' alias). */
    }

    requirement def <'POSIX-2024-XCU-TIME'> XcuTimeUtility {
        @NormativeRef {
            'standard' = "IEEE Std 1003.1-2024";
            volume = "XCU";
            clause = "time";
            normType = "shall";
        }
        doc /* The time utility shall execute a utility and report elapsed real, user, and system CPU times to stderr. */
    }

    requirement def <'POSIX-2024-XCU-TOUCH'> XcuTouchUtility {
        @NormativeRef {
            'standard' = "IEEE Std 1003.1-2024";
            volume = "XCU";
            clause = "touch";
            normType = "shall";
        }
        doc /* The touch utility shall change file access and modification timestamps or create missing empty files. */
    }

    requirement def <'POSIX-2024-XCU-TR'> XcuTrUtility {
        @NormativeRef {
            'standard' = "IEEE Std 1003.1-2024";
            volume = "XCU";
            clause = "tr";
            normType = "shall";
        }
        doc /* The tr utility shall translate, squeeze, or delete characters read from standard input. */
    }

    requirement def <'POSIX-2024-XCU-TRUE'> XcuTrueUtility {
        @NormativeRef {
            'standard' = "IEEE Std 1003.1-2024";
            volume = "XCU";
            clause = "true";
            normType = "shall";
        }
        doc /* The true utility shall return a zero (successful) exit status unconditionally. */
    }

    requirement def <'POSIX-2024-XCU-TSORT'> XcuTsortUtility {
        @NormativeRef {
            'standard' = "IEEE Std 1003.1-2024";
            volume = "XCU";
            clause = "tsort";
            normType = "shall";
        }
        doc /* The tsort utility shall perform a topological sort of directed graph node pairs from input. */
    }

    requirement def <'POSIX-2024-XCU-TTY'> XcuTtyUtility {
        @NormativeRef {
            'standard' = "IEEE Std 1003.1-2024";
            volume = "XCU";
            clause = "tty";
            normType = "shall";
        }
        doc /* The tty utility shall write the pathname of the terminal connected to standard input. */
    }

    requirement def <'POSIX-2024-XCU-UNAME'> XcuUnameUtility {
        @NormativeRef {
            'standard' = "IEEE Std 1003.1-2024";
            volume = "XCU";
            clause = "uname";
            normType = "shall";
        }
        doc /* The uname utility shall write system identification fields from uname() to standard output. */
    }

    requirement def <'POSIX-2024-XCU-UNEXPAND'> XcuUnexpandUtility {
        @NormativeRef {
            'standard' = "IEEE Std 1003.1-2024";
            volume = "XCU";
            clause = "unexpand";
            normType = "shall";
        }
        doc /* The unexpand utility shall convert sequences of leading or all spaces into horizontal tab characters. */
    }

    requirement def <'POSIX-2024-XCU-UNIQ'> XcuUniqUtility {
        @NormativeRef {
            'standard' = "IEEE Std 1003.1-2024";
            volume = "XCU";
            clause = "uniq";
            normType = "shall";
        }
        doc /* The uniq utility shall filter or count adjacent matching lines in sorted input. */
    }

    requirement def <'POSIX-2024-XCU-UNLINK'> XcuUnlinkUtility {
        @NormativeRef {
            'standard' = "IEEE Std 1003.1-2024";
            volume = "XCU";
            clause = "unlink";
            normType = "shall";
        }
        doc /* The unlink utility shall remove one directory entry via the unlink() system call. */
    }

    requirement def <'POSIX-2024-XCU-WC'> XcuWcUtility {
        @NormativeRef {
            'standard' = "IEEE Std 1003.1-2024";
            volume = "XCU";
            clause = "wc";
            normType = "shall";
        }
        doc /* The wc utility shall count and write newline, word, and byte counts for each input file. */
    }

    requirement def <'POSIX-2024-XCU-WHO'> XcuWhoUtility {
        @NormativeRef {
            'standard' = "IEEE Std 1003.1-2024";
            volume = "XCU";
            clause = "who";
            normType = "shall";
        }
        doc /* The who utility shall display logged-in user session records. */
    }

    requirement def <'POSIX-2024-XCU-XARGS'> XcuXargsUtility {
        @NormativeRef {
            'standard' = "IEEE Std 1003.1-2024";
            volume = "XCU";
            clause = "xargs";
            normType = "shall";
        }
        doc /* The xargs utility shall construct and execute command lines from items read on standard input. */
    }

    requirement def <'POSIX-2024-XCU-AWK-01'> XcuAwkUtilityLeaf01 {
        @NormativeRef {
            'standard' = "IEEE Std 1003.1-2024";
            volume = "XCU";
            clause = "awk";
            normType = "shall";
        }
        doc /* The program core shall parse awk field splitters, pattern actions, and expressions within bounded buffers. */
    }

    requirement def <'POSIX-2024-XCU-AWK-02'> XcuAwkUtilityLeaf02 {
        @NormativeRef {
            'standard' = "IEEE Std 1003.1-2024";
            volume = "XCU";
            clause = "awk";
            normType = "shall";
        }
        doc /* The awk frontend shall execute POSIX awk scripts across input streams and return compliant exit codes. */
    }

    requirement def <'POSIX-2024-XCU-GENCAT-01'> XcuGencatUtilityLeaf01 {
        @NormativeRef {
            'standard' = "IEEE Std 1003.1-2024";
            volume = "XCU";
            clause = "gencat";
            normType = "shall";
        }
        doc /* The parser core shall validate message catalog directives, set identifiers, and quoted strings safely. */
    }

    requirement def <'POSIX-2024-XCU-GENCAT-02'> XcuGencatUtilityLeaf02 {
        @NormativeRef {
            'standard' = "IEEE Std 1003.1-2024";
            volume = "XCU";
            clause = "gencat";
            normType = "shall";
        }
        doc /* The gencat utility shall merge formatted message catalogs and write binary output files safely. */
    }

    requirement def <'POSIX-2024-XCU-GETCONF-01'> XcuGetconfUtilityLeaf01 {
        @NormativeRef {
            'standard' = "IEEE Std 1003.1-2024";
            volume = "XCU";
            clause = "getconf";
            normType = "shall";
        }
        doc /* The system-utility core shall resolve POSIX configuration variable names and pathconf keys safely. */
    }

    requirement def <'POSIX-2024-XCU-GETCONF-02'> XcuGetconfUtilityLeaf02 {
        @NormativeRef {
            'standard' = "IEEE Std 1003.1-2024";
            volume = "XCU";
            clause = "getconf";
            normType = "shall";
        }
        doc /* The getconf utility shall print POSIX system or path configuration values and report unknown keys. */
    }

    requirement def <'POSIX-2024-XCU-GETTEXT-01'> XcuGettextUtilityLeaf01 {
        @NormativeRef {
            'standard' = "IEEE Std 1003.1-2024";
            volume = "XCU";
            clause = "gettext";
            normType = "shall";
        }
        doc /* The system-utility core shall parse gettext domain options, message keys, and escape sequences safely. */
    }

    requirement def <'POSIX-2024-XCU-GETTEXT-02'> XcuGettextUtilityLeaf02 {
        @NormativeRef {
            'standard' = "IEEE Std 1003.1-2024";
            volume = "XCU";
            clause = "gettext";
            normType = "shall";
        }
        doc /* The gettext utility shall look up translated strings from the active message domain safely. */
    }

    requirement def <'POSIX-2024-XCU-GREP-01'> XcuGrepUtilityLeaf01 {
        @NormativeRef {
            'standard' = "IEEE Std 1003.1-2024";
            volume = "XCU";
            clause = "grep";
            normType = "shall";
        }
        doc /* The search core shall compile regular expressions and match bounded lines without backtracking overflow. */
    }

    requirement def <'POSIX-2024-XCU-GREP-02'> XcuGrepUtilityLeaf02 {
        @NormativeRef {
            'standard' = "IEEE Std 1003.1-2024";
            volume = "XCU";
            clause = "grep";
            normType = "shall";
        }
        doc /* The grep frontend shall scan input files, format matching lines, and return POSIX match status. */
    }

    requirement def <'POSIX-2024-XCU-ICONV-01'> XcuIconvUtilityLeaf01 {
        @NormativeRef {
            'standard' = "IEEE Std 1003.1-2024";
            volume = "XCU";
            clause = "iconv";
            normType = "shall";
        }
        doc /* The system-utility core shall validate iconv encoding names, option flags, and byte-conversion bounds. */
    }

    requirement def <'POSIX-2024-XCU-ICONV-02'> XcuIconvUtilityLeaf02 {
        @NormativeRef {
            'standard' = "IEEE Std 1003.1-2024";
            volume = "XCU";
            clause = "iconv";
            normType = "shall";
        }
        doc /* The iconv utility shall transcode character streams between supported encodings and report invalid bytes. */
    }

    requirement def <'POSIX-2024-XCU-JOIN-01'> XcuJoinUtilityLeaf01 {
        @NormativeRef {
            'standard' = "IEEE Std 1003.1-2024";
            volume = "XCU";
            clause = "join";
            normType = "shall";
        }
        doc /* The parser core shall parse join field options, output formats, and delimited key comparisons safely. */
    }

    requirement def <'POSIX-2024-XCU-JOIN-02'> XcuJoinUtilityLeaf02 {
        @NormativeRef {
            'standard' = "IEEE Std 1003.1-2024";
            volume = "XCU";
            clause = "join";
            normType = "shall";
        }
        doc /* The join utility shall merge sorted input files on matching key fields with POSIX formatting. */
    }

    requirement def <'POSIX-2024-XCU-LOCALE-01'> XcuLocaleUtilityLeaf01 {
        @NormativeRef {
            'standard' = "IEEE Std 1003.1-2024";
            volume = "XCU";
            clause = "locale";
            normType = "shall";
        }
        doc /* The system-utility core shall format POSIX locale categories, charmap metadata, and keyword tables. */
    }

    requirement def <'POSIX-2024-XCU-LOCALE-02'> XcuLocaleUtilityLeaf02 {
        @NormativeRef {
            'standard' = "IEEE Std 1003.1-2024";
            volume = "XCU";
            clause = "locale";
            normType = "shall";
        }
        doc /* The locale utility shall print active locale environment variables and category keywords safely. */
    }

    requirement def <'POSIX-2024-XCU-LOCALEDEF-01'> XcuLocaledefUtilityLeaf01 {
        @NormativeRef {
            'standard' = "IEEE Std 1003.1-2024";
            volume = "XCU";
            clause = "localedef";
            normType = "shall";
        }
        doc /* The system-utility core shall validate localedef category definitions, charmap symbols, and bounds. */
    }

    requirement def <'POSIX-2024-XCU-LOCALEDEF-02'> XcuLocaledefUtilityLeaf02 {
        @NormativeRef {
            'standard' = "IEEE Std 1003.1-2024";
            volume = "XCU";
            clause = "localedef";
            normType = "shall";
        }
        doc /* The localedef utility shall compile POSIX locale definitions and report syntax errors cleanly. */
    }

    requirement def <'POSIX-2024-XCU-LOGGER-01'> XcuLoggerUtilityLeaf01 {
        @NormativeRef {
            'standard' = "IEEE Std 1003.1-2024";
            volume = "XCU";
            clause = "logger";
            normType = "shall";
        }
        doc /* The system-utility core shall format syslog facility priorities, tags, and bounded message payloads. */
    }

    requirement def <'POSIX-2024-XCU-LOGGER-02'> XcuLoggerUtilityLeaf02 {
        @NormativeRef {
            'standard' = "IEEE Std 1003.1-2024";
            volume = "XCU";
            clause = "logger";
            normType = "shall";
        }
        doc /* The logger utility shall submit command-line or standard-input messages to the system log safely. */
    }

    requirement def <'POSIX-2024-XCU-LP-01'> XcuLpUtilityLeaf01 {
        @NormativeRef {
            'standard' = "IEEE Std 1003.1-2024";
            volume = "XCU";
            clause = "lp";
            normType = "shall";
        }
        doc /* The system-utility core shall validate lp destination names, copy counts, and job-title limits. */
    }

    requirement def <'POSIX-2024-XCU-LP-02'> XcuLpUtilityLeaf02 {
        @NormativeRef {
            'standard' = "IEEE Std 1003.1-2024";
            volume = "XCU";
            clause = "lp";
            normType = "shall";
        }
        doc /* The lp utility shall queue print jobs for input files and report job identifiers safely. */
    }

    requirement def <'POSIX-2024-XCU-LS-01'> XcuLsUtilityLeaf01 {
        @NormativeRef {
            'standard' = "IEEE Std 1003.1-2024";
            volume = "XCU";
            clause = "ls";
            normType = "shall";
        }
        doc /* The filesystem core shall format directory entries, permission strings, and sorted listings safely. */
    }

    requirement def <'POSIX-2024-XCU-LS-02'> XcuLsUtilityLeaf02 {
        @NormativeRef {
            'standard' = "IEEE Std 1003.1-2024";
            volume = "XCU";
            clause = "ls";
            normType = "shall";
        }
        doc /* The filesystem frontend shall list directory contents and honour POSIX ls display options. */
    }

    requirement def <'POSIX-2024-XCU-M4-01'> XcuM4UtilityLeaf01 {
        @NormativeRef {
            'standard' = "IEEE Std 1003.1-2024";
            volume = "XCU";
            clause = "m4";
            normType = "shall";
        }
        doc /* The parser core shall expand m4 macros, quoted strings, and recursion depth within fixed bounds. */
    }

    requirement def <'POSIX-2024-XCU-M4-02'> XcuM4UtilityLeaf02 {
        @NormativeRef {
            'standard' = "IEEE Std 1003.1-2024";
            volume = "XCU";
            clause = "m4";
            normType = "shall";
        }
        doc /* The m4 utility shall preprocess input streams and report macro errors with compliant status. */
    }

    requirement def <'POSIX-2024-XCU-NGETTEXT-01'> XcuNgettextUtilityLeaf01 {
        @NormativeRef {
            'standard' = "IEEE Std 1003.1-2024";
            volume = "XCU";
            clause = "ngettext";
            normType = "shall";
        }
        doc /* The system-utility core shall select singular or plural gettext templates using numeric counts. */
    }

    requirement def <'POSIX-2024-XCU-NGETTEXT-02'> XcuNgettextUtilityLeaf02 {
        @NormativeRef {
            'standard' = "IEEE Std 1003.1-2024";
            volume = "XCU";
            clause = "ngettext";
            normType = "shall";
        }
        doc /* The ngettext utility shall print plural-form translations for the requested domain and count. */
    }

    requirement def <'POSIX-2024-XCU-NROFF-01'> XcuNroffUtilityLeaf01 {
        @NormativeRef {
            'standard' = "VICTORIOS-DOC";
            volume = "Manual Formatter";
            clause = "mdoc / man roff subset";
            normType = "shall";
        }
        doc /* The mdoc parser shall decode FreeBSD manual macros into bounded formatted text lines safely. */
    }

    requirement def <'POSIX-2024-XCU-NROFF-02'> XcuNroffUtilityLeaf02 {
        @NormativeRef {
            'standard' = "VICTORIOS-DOC";
            volume = "Manual Formatter";
            clause = "mdoc / man roff subset";
            normType = "shall";
        }
        doc /* The nroff utility shall render manual pages to standard output without buffer overruns. */
    }

    requirement def <'POSIX-2024-XCU-PATHCHK-01'> XcuPathchkUtilityLeaf01 {
        @NormativeRef {
            'standard' = "IEEE Std 1003.1-2024";
            volume = "XCU";
            clause = "pathchk";
            normType = "shall";
        }
        doc /* The parser core shall validate pathname lengths, component limits, and portable character sets. */
    }

    requirement def <'POSIX-2024-XCU-PATHCHK-02'> XcuPathchkUtilityLeaf02 {
        @NormativeRef {
            'standard' = "IEEE Std 1003.1-2024";
            volume = "XCU";
            clause = "pathchk";
            normType = "shall";
        }
        doc /* The pathchk utility shall verify path portability rules and return non-zero status on violations. */
    }

    requirement def <'POSIX-2024-XCU-PAX-01'> XcuPaxUtilityLeaf01 {
        @NormativeRef {
            'standard' = "IEEE Std 1003.1-2024";
            volume = "XCU";
            clause = "pax";
            normType = "shall";
        }
        doc /* The parser core shall validate pax archive headers, paths, and record sizes without overflow. */
    }

    requirement def <'POSIX-2024-XCU-PAX-02'> XcuPaxUtilityLeaf02 {
        @NormativeRef {
            'standard' = "IEEE Std 1003.1-2024";
            volume = "XCU";
            clause = "pax";
            normType = "shall";
        }
        doc /* The pax utility shall list, archive, and extract portable file sets safely. */
    }

    requirement def <'POSIX-2024-XCU-PR-01'> XcuPrUtilityLeaf01 {
        @NormativeRef {
            'standard' = "IEEE Std 1003.1-2024";
            volume = "XCU";
            clause = "pr";
            normType = "shall";
        }
        doc /* The parser core shall compute pr page headers, column widths, and line pagination within bounds. */
    }

    requirement def <'POSIX-2024-XCU-PR-02'> XcuPrUtilityLeaf02 {
        @NormativeRef {
            'standard' = "IEEE Std 1003.1-2024";
            volume = "XCU";
            clause = "pr";
            normType = "shall";
        }
        doc /* The pr utility shall paginate input files into formatted output pages safely. */
    }

    requirement def <'POSIX-2024-XCU-SH-01'> XcuShUtilityLeaf01 {
        @NormativeRef {
            'standard' = "IEEE Std 1003.1-2024";
            volume = "XCU";
            clause = "Sec. 2 / sh";
            normType = "shall";
        }
        doc /* The shell core shall tokenise pipelines, expand parameters, and parse control structures within bounds. */
    }

    requirement def <'POSIX-2024-XCU-SH-02'> XcuShUtilityLeaf02 {
        @NormativeRef {
            'standard' = "IEEE Std 1003.1-2024";
            volume = "XCU";
            clause = "Sec. 2 / sh";
            normType = "shall";
        }
        doc /* The utility dispatch header shall declare sovereign XCU entry points and shared command tables. */
    }

    requirement def <'POSIX-2024-XCU-SH-03'> XcuShUtilityLeaf03 {
        @NormativeRef {
            'standard' = "IEEE Std 1003.1-2024";
            volume = "XCU";
            clause = "Sec. 2 / sh";
            normType = "shall";
        }
        doc /* The multi-call entry point shall dispatch argv[0] basenames to the matching sovereign XCU utility. */
    }

    requirement def <'POSIX-2024-XCU-SH-04'> XcuShUtilityLeaf04 {
        @NormativeRef {
            'standard' = "IEEE Std 1003.1-2024";
            volume = "XCU";
            clause = "Sec. 2 / sh";
            normType = "shall";
        }
        doc /* The shell frontend shall execute commands, redirections, traps, and pipelines per POSIX sh rules. */
    }

    requirement def <'POSIX-2024-XCU-SH-05'> XcuShUtilityLeaf05 {
        @NormativeRef {
            'standard' = "IEEE Std 1003.1-2024";
            volume = "XCU";
            clause = "Sec. 2 / sh";
            normType = "shall";
        }
        doc /* The shell expansion module shall evaluate parameter substitutions, quote removal, and bounded 64-bit arithmetic expressions. */
    }

    requirement def <'POSIX-2024-XCU-TEST-01'> XcuTestUtilityLeaf01 {
        @NormativeRef {
            'standard' = "IEEE Std 1003.1-2024";
            volume = "XCU";
            clause = "test";
            normType = "shall";
        }
        doc /* The program core shall evaluate POSIX test file, string, and integer expressions without overflow. */
    }

    requirement def <'POSIX-2024-XCU-TEST-02'> XcuTestUtilityLeaf02 {
        @NormativeRef {
            'standard' = "IEEE Std 1003.1-2024";
            volume = "XCU";
            clause = "test";
            normType = "shall";
        }
        doc /* The system-utility frontend shall invoke test and bracket expressions with compliant exit codes. */
    }

    requirement def <'POSIX-2024-XCU-WC-01'> XcuWcUtilityLeaf01 {
        @NormativeRef {
            'standard' = "IEEE Std 1003.1-2024";
            volume = "XCU";
            clause = "wc";
            normType = "shall";
        }
        doc /* The text core shall count lines, words, bytes, and characters without integer overflow. */
    }

    requirement def <'POSIX-2024-XCU-WC-02'> XcuWcUtilityLeaf02 {
        @NormativeRef {
            'standard' = "IEEE Std 1003.1-2024";
            volume = "XCU";
            clause = "wc";
            normType = "shall";
        }
        doc /* The text frontend shall report POSIX wc counts for files and standard input safely. */
    }

    requirement def <'POSIX-2024-XCU-LS-03'> XcuLsUtilityLeaf03 {
        @NormativeRef {
            'standard' = "IEEE Std 1003.1-2024";
            volume = "XCU";
            clause = "chmod / chown / ln / mkdir / df / du / touch";
            normType = "shall";
        }
        doc /* The filesystem-metadata CLI unit shall execute chmod, chown, ln, mkdir, df, du, and touch utilities. */
    }

    requirement def <'POSIX-2024-XCU-SH-06'> XcuShUtilityLeaf06 {
        @NormativeRef {
            'standard' = "IEEE Std 1003.1-2024";
            volume = "XCU";
            clause = "sh built-ins / getopts";
            normType = "shall";
        }
        doc /* The shell built-ins unit shall execute POSIX special built-ins, regular built-ins, and getopts option parsing. */
    }

    requirement def <'POSIX-2024-XCU-SH-07'> XcuShUtilityLeaf07 {
        @NormativeRef {
            'standard' = "IEEE Std 1003.1-2024";
            volume = "XCU";
            clause = "sh job control / trap";
            normType = "shall";
        }
        doc /* The shell job-control unit shall manage background jobs, process groups, and signal trap handlers. */
    }

    requirement def <'POSIX-2024-XCU-TEST-03'> XcuTestUtilityLeaf03 {
        @NormativeRef {
            'standard' = "IEEE Std 1003.1-2024";
            volume = "XCU";
            clause = "date / sleep / timeout / time / uname / nohup / xargs";
            normType = "shall";
        }
        doc /* The system-time CLI unit shall execute date, sleep, timeout, time, uname, nohup, and xargs utilities. */
    }

    requirement def <'POSIX-2024-XCU-WC-03'> XcuWcUtilityLeaf03 {
        @NormativeRef {
            'standard' = "IEEE Std 1003.1-2024";
            volume = "XCU";
            clause = "sort / uniq / comm / fold / expand / unexpand / nl / od";
            normType = "shall";
        }
        doc /* The text-sorting CLI unit shall execute sort, uniq, comm, fold, expand, unexpand, nl, and od utilities. */
    }
}
