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
        doc /* Execute pattern-action programs over input records split into bounded fields.
               Operands: program text or -f progfile followed by optional input file paths (stdin if omitted or '-').
               Options: -F sep (field separator), -v var=val (pre-execution variable assignment), -f progfile.
               Behavior: support BEGIN/END blocks, numeric/string comparisons, built-in variables (NR, NF, FS, OFS), and print/printf actions.
               Exit status: 0 on success, >0 on syntax error, invalid option, or I/O error.
               Safety: statically bound field splitting, record buffers, and loop iterations with zero UB. */
    }

    requirement def <'POSIX-2024-XCU-BASENAME'> XcuBasenameUtility {
        @NormativeRef {
            'standard' = "IEEE Std 1003.1-2024";
            volume = "XCU";
            clause = "basename";
            normType = "shall";
        }
        doc /* Return the non-directory portion of a pathname string with optional suffix removal.
               Operands: string [suffix].
               Options: none beyond '--' operand delimiter.
               Behavior: strip trailing slashes, return '/' for all-slash input, return '.' for empty input, and remove suffix only when strictly shorter than basename.
               Exit status: 0 on success, >0 on missing/excess operands or write error.
               Safety: statically bounded path scanning and null-pointer rejection. */
    }

    requirement def <'POSIX-2024-XCU-BC'> XcuBcUtility {
        @NormativeRef {
            'standard' = "IEEE Std 1003.1-2024";
            volume = "XCU";
            clause = "bc";
            normType = "shall";
        }
        doc /* Evaluate arbitrary-precision or bounded integer arithmetic expressions from files or stdin.
               Operands: optional input file paths (stdin when omitted).
               Options: -l (math library compatibility mode).
               Behavior: evaluate +, -, *, /, %, ^, comparisons, parentheses, and assignment statements; write results to stdout.
               Exit status: 0 on success, >0 on syntax error, division by zero, or exponent overflow.
               Safety: bound recursion depth, reject division/modulo by zero, and bound integer exponentiation (0..30). */
    }

    requirement def <'POSIX-2024-XCU-CAT'> XcuCatUtility {
        @NormativeRef {
            'standard' = "IEEE Std 1003.1-2024";
            volume = "XCU";
            clause = "cat";
            normType = "shall";
        }
        doc /* Concatenate and write files sequentially to standard output.
               Operands: optional file paths ('-' selects stdin; default is stdin when none given).
               Options: -u (unbuffered output).
               Behavior: copy bytes verbatim without interpretation; emit diagnostics on unreadable files and continue with remaining operands.
               Exit status: 0 if all files succeed, >0 if any open, read, or write fails.
               Safety: use fixed-size read/write buffers and handle short writes and EINTR safely. */
    }

    requirement def <'POSIX-2024-XCU-CHGRP'> XcuChgrpUtility {
        @NormativeRef {
            'standard' = "IEEE Std 1003.1-2024";
            volume = "XCU";
            clause = "chgrp";
            normType = "shall";
        }
        doc /* Change the group ownership of specified files and directories.
               Operands: group name or numeric gid followed by one or more file paths.
               Options: -h (affect symlink itself), -R (recursive traversal), -H/-L/-P (symlink traversal policy).
               Behavior: resolve group via getgrnam or numeric gid; invoke chown/lchown preserving uid; report failures to stderr.
               Exit status: 0 on complete success, >0 on invalid group or permission/I/O error.
               Safety: bound recursion depth and validate numeric gid overflow before conversion. */
    }

    requirement def <'POSIX-2024-XCU-CHMOD'> XcuChmodUtility {
        @NormativeRef {
            'standard' = "IEEE Std 1003.1-2024";
            volume = "XCU";
            clause = "chmod";
            normType = "shall";
        }
        doc /* Change file mode permission bits using octal or symbolic specifications.
               Operands: mode specification followed by one or more file paths.
               Options: -R (recursive traversal).
               Behavior: accept octal modes (0000..7777) and comma-separated symbolic clauses [ugoa]*[+-=][rwxXst]+ applied to current mode bits.
               Exit status: 0 on success, >0 on invalid mode specification or chmod failure.
               Safety: formally verify parseChmodMode masks results to 07777 and rejects null/malformed specs. */
    }

    requirement def <'POSIX-2024-XCU-CHOWN'> XcuChownUtility {
        @NormativeRef {
            'standard' = "IEEE Std 1003.1-2024";
            volume = "XCU";
            clause = "chown";
            normType = "shall";
        }
        doc /* Change the user and optional group ownership of specified files.
               Operands: owner[:group] followed by one or more file paths.
               Options: -h (affect symlink itself), -R (recursive traversal), -H/-L/-P (symlink traversal policy).
               Behavior: resolve names via getpwnam/getgrnam or decimal IDs; preserve omitted group or user component.
               Exit status: 0 on success, >0 on unknown user/group or chown error.
               Safety: bound recursion depth and validate numeric ID parsing without overflow. */
    }

    requirement def <'POSIX-2024-XCU-CKSUM'> XcuCksumUtility {
        @NormativeRef {
            'standard' = "IEEE Std 1003.1-2024";
            volume = "XCU";
            clause = "cksum";
            normType = "shall";
        }
        doc /* Compute and write IEEE Std 1003.1 CRC-32 checksum and octet count for each input file.
               Operands: optional file paths (stdin when omitted).
               Options: none beyond '--' operand delimiter.
               Behavior: use polynomial 0x04C11DB7 MSB-first, append input byte length in little-endian octets, bitwise complement result, and print "<crc> <bytes>[ <file>]".
               Exit status: 0 on success, >0 if any file fails to open or read.
               Safety: formally verify updatePosixCrc32 and finalizePosixCrc32 under ESBMC with bounded loops. */
    }

    requirement def <'POSIX-2024-XCU-CMP'> XcuCmpUtility {
        @NormativeRef {
            'standard' = "IEEE Std 1003.1-2024";
            volume = "XCU";
            clause = "cmp";
            normType = "shall";
        }
        doc /* Compare two files byte by byte and report the first difference or all differences.
               Operands: file1 file2 (either may be '-' for stdin).
               Options: -l (write byte offset in decimal and differing bytes in octal), -s (silent mode).
               Behavior: write "<file1> <file2> differ: char <n>, line <l>" on first mismatch by default; emit EOF notice if one file is shorter.
               Exit status: 0 if identical, 1 if files differ, >1 on usage or I/O error.
               Safety: use fixed-size comparison buffers and check both read return values for errors. */
    }

    requirement def <'POSIX-2024-XCU-COMM'> XcuCommUtility {
        @NormativeRef {
            'standard' = "IEEE Std 1003.1-2024";
            volume = "XCU";
            clause = "comm";
            normType = "shall";
        }
        doc /* Select or reject lines common to two lexically sorted files.
               Operands: file1 file2 (either may be '-' for stdin).
               Options: -1 (suppress lines unique to file1), -2 (suppress unique to file2), -3 (suppress common lines).
               Behavior: emit up to three tab-separated columns reflecting set difference and intersection in a single linear merge pass.
               Exit status: 0 on success, >0 on invalid option or I/O error.
               Safety: bound line buffers and handle arbitrarily long lines without out-of-bounds writes. */
    }

    requirement def <'POSIX-2024-XCU-CP'> XcuCpUtility {
        @NormativeRef {
            'standard' = "IEEE Std 1003.1-2024";
            volume = "XCU";
            clause = "cp";
            normType = "shall";
        }
        doc /* Copy files and directory hierarchies from source operands to a destination path.
               Operands: source_file... target_file or target_dir.
               Options: -f (force unlink on open failure), -i (prompt before overwrite), -p (preserve mode, ownership, timestamps), -R/-r (recursive), -H/-L/-P.
               Behavior: reject copying a directory onto a non-directory; create missing destination files with matching permissions masked by umask unless -p is given.
               Exit status: 0 on success, >0 on any copy, stat, or permission error.
               Safety: bound path buffers, guard against self-copy truncation, and close all descriptors on error paths. */
    }

    requirement def <'POSIX-2024-XCU-CUT'> XcuCutUtility {
        @NormativeRef {
            'standard' = "IEEE Std 1003.1-2024";
            volume = "XCU";
            clause = "cut";
            normType = "shall";
        }
        doc /* Extract selected byte, character, or delimited field ranges from each input line.
               Operands: optional file paths (stdin when omitted or '-').
               Options: -b list (bytes), -c list (characters), -f list (fields), -d delim (field delimiter, default tab), -n (do not split multibyte), -s (suppress lines without delimiter).
               Behavior: accept comma-separated 1-based ranges (N, N-M, -M, N-) and emit selected slices in input order.
               Exit status: 0 on success, >0 on invalid range list or I/O error.
               Safety: formally verify parseCutRanges rejects zero, inverted, and overflowing ranges. */
    }

    requirement def <'POSIX-2024-XCU-DATE'> XcuDateUtility {
        @NormativeRef {
            'standard' = "IEEE Std 1003.1-2024";
            volume = "XCU";
            clause = "date";
            normType = "shall";
        }
        doc /* Write the current system date and time using default or strftime format strings.
               Operands: optional +format operand.
               Options: -u (use Coordinated Universal Time).
               Behavior: query time() and format with gmtime() or localtime() and strftime(); emit trailing newline.
               Exit status: 0 on success, >0 on invalid option or format failure.
               Safety: use fixed-size output buffers and verify strftime return value fits before printing. */
    }

    requirement def <'POSIX-2024-XCU-DD'> XcuDdUtility {
        @NormativeRef {
            'standard' = "IEEE Std 1003.1-2024";
            volume = "XCU";
            clause = "dd";
            normType = "shall";
        }
        doc /* Convert and copy a file using explicit block sizes, offsets, and counts.
               Operands: if=file, of=file, ibs=n, obs=n, bs=n, count=n, skip=n, seek=n, conv=list.
               Options: operand key=value pairs only.
               Behavior: support b (512), k/K (1024), and m/M (1048576) size suffixes; report full and partial input/output record counts to stderr.
               Exit status: 0 on success, >0 on invalid operand, overflow, or I/O error.
               Safety: formally verify parseDdSize detects integer overflow on multiplication and rejects malformed suffixes. */
    }

    requirement def <'POSIX-2024-XCU-DF'> XcuDfUtility {
        @NormativeRef {
            'standard' = "IEEE Std 1003.1-2024";
            volume = "XCU";
            clause = "df";
            normType = "shall";
        }
        doc /* Report free and used space for mounted filesystems.
               Operands: optional file or directory paths.
               Options: -k (1024-byte blocks), -P (portable output format), -t (include total line).
               Behavior: query statvfs() for each filesystem and print Filesystem, 512/1024-blocks, Used, Available, Capacity, and Mounted on columns.
               Exit status: 0 on success, >0 on invalid option or statvfs failure.
               Safety: guard against division by zero when total blocks equals zero and avoid integer overflow. */
    }

    requirement def <'POSIX-2024-XCU-DIFF'> XcuDiffUtility {
        @NormativeRef {
            'standard' = "IEEE Std 1003.1-2024";
            volume = "XCU";
            clause = "diff";
            normType = "shall";
        }
        doc /* Compare two text files line by line and emit edit instructions or unified hunks.
               Operands: file1 file2 (either may be '-' for stdin).
               Options: -u (unified format), -U n (context lines), -c/-C n (context format), -b (ignore trailing/amount of blank change), -i (ignore case), -r (recursive).
               Behavior: compute minimal line differences and print formatted hunk headers (@@ -a,b +c,d @@) and line prefixes.
               Exit status: 0 if no differences, 1 if differences found, >1 on error.
               Safety: bound line storage and hunk header formatting with zero integer overflow. */
    }

    requirement def <'POSIX-2024-XCU-DIRNAME'> XcuDirnameUtility {
        @NormativeRef {
            'standard' = "IEEE Std 1003.1-2024";
            volume = "XCU";
            clause = "dirname";
            normType = "shall";
        }
        doc /* Return the directory prefix portion of a pathname string.
               Operands: string.
               Options: none beyond '--' operand delimiter.
               Behavior: strip trailing slashes and final path component; return '/' for root/all-slash paths and '.' when no slash remains.
               Exit status: 0 on success, >0 on wrong operand count or write error.
               Safety: formally verify computeDirname always returns a non-empty bounded slice for any input. */
    }

    requirement def <'POSIX-2024-XCU-DU'> XcuDuUtility {
        @NormativeRef {
            'standard' = "IEEE Std 1003.1-2024";
            volume = "XCU";
            clause = "du";
            normType = "shall";
        }
        doc /* Estimate file space usage recursively for files and directories.
               Operands: optional file or directory paths (default '.').
               Options: -a (report all files), -k (1024-byte blocks), -s (summarize total per operand), -x (stay on one filesystem), -H/-L.
               Behavior: accumulate block usage via lstat/stat without double-counting hard-linked inodes where tracked.
               Exit status: 0 on success, >0 on unreadable directory or stat failure.
               Safety: bound directory recursion depth and accumulate totals with 64-bit unsigned arithmetic. */
    }

    requirement def <'POSIX-2024-XCU-ECHO'> XcuEchoUtility {
        @NormativeRef {
            'standard' = "IEEE Std 1003.1-2024";
            volume = "XCU";
            clause = "echo";
            normType = "shall";
        }
        doc /* Write space-separated string arguments followed by a newline to standard output.
               Operands: zero or more strings.
               Options: no POSIX options; support -n compatibility only where permitted, and preserve POSIX backslash escape handling.
               Behavior: separate operands with a single space and emit trailing newline unless suppressed by escape sequence.
               Exit status: 0 on success, >0 on write error.
               Safety: bounded argument iteration with checked stdout error state. */
    }

    requirement def <'POSIX-2024-XCU-ED'> XcuEdUtility {
        @NormativeRef {
            'standard' = "IEEE Std 1003.1-2024";
            volume = "XCU";
            clause = "ed";
            normType = "shall";
        }
        doc /* Provide the standard POSIX line-oriented interactive text editor.
               Operands: optional initial file path.
               Options: -p string (command prompt), -s (suppress byte counts and diagnostics).
               Behavior: parse line addresses (., $, N, +N, -N) and execute commands a, c, d, i, p, n, q, Q, r, s, w, and =.
               Exit status: 0 on clean exit, >0 on error or invalid command.
               Safety: formally verify parseEdAddress enforces [0, lastLine] bounds and rejects malformed address syntax. */
    }

    requirement def <'POSIX-2024-XCU-ENV'> XcuEnvUtility {
        @NormativeRef {
            'standard' = "IEEE Std 1003.1-2024";
            volume = "XCU";
            clause = "env";
            normType = "shall";
        }
        doc /* Set the environment for a command invocation or print the current environment.
               Operands: optional name=value assignments followed by optional utility [argument...].
               Options: -i (ignore inherited environment).
               Behavior: print environ lines when no utility is given; otherwise apply assignments and call execvp().
               Exit status: 0 when printing, 126 if utility not executable, 127 if not found, otherwise utility exit status.
               Safety: bound environment table modifications and check allocation/exec failures cleanly. */
    }

    requirement def <'POSIX-2024-XCU-EXPAND'> XcuExpandUtility {
        @NormativeRef {
            'standard' = "IEEE Std 1003.1-2024";
            volume = "XCU";
            clause = "expand";
            normType = "shall";
        }
        doc /* Convert horizontal tab characters into spaces according to configured tab stops.
               Operands: optional file paths (stdin when omitted).
               Options: -t tablist (single spacing or comma-separated column stops; default 8).
               Behavior: track current column offset per line, reset at newline, and emit spaces up to the next tab stop.
               Exit status: 0 on success, >0 on invalid tab stop list or I/O error.
               Safety: formally verify expandTabsLine bounds output and guarantees null termination. */
    }

    requirement def <'POSIX-2024-XCU-EXPR'> XcuExprUtility {
        @NormativeRef {
            'standard' = "IEEE Std 1003.1-2024";
            volume = "XCU";
            clause = "expr";
            normType = "shall";
        }
        doc /* Evaluate arithmetic, comparison, logical, and pattern-matching expressions from arguments.
               Operands: expression tokens as separate arguments.
               Options: none beyond '--' operand delimiter.
               Behavior: support |, &, =, !=, <, <=, >, >=, +, -, *, /, %, :, and parentheses; print result to stdout.
               Exit status: 0 if result is non-null/non-zero, 1 if null or 0, 2 if invalid expression, >2 on error.
               Safety: reject division/modulo by zero and bound recursion depth. */
    }

    requirement def <'POSIX-2024-XCU-FALSE'> XcuFalseUtility {
        @NormativeRef {
            'standard' = "IEEE Std 1003.1-2024";
            volume = "XCU";
            clause = "false";
            normType = "shall";
        }
        doc /* Return a non-zero (unsuccessful) exit status unconditionally.
               Operands: none (arguments ignored).
               Options: none.
               Behavior: perform no I/O and exit immediately with status 1.
               Exit status: always non-zero (1).
               Safety: pure constant exit path with zero memory allocation or I/O. */
    }

    requirement def <'POSIX-2024-XCU-FILE'> XcuFileUtility {
        @NormativeRef {
            'standard' = "IEEE Std 1003.1-2024";
            volume = "XCU";
            clause = "file";
            normType = "shall";
        }
        doc /* Determine and report the type of each specified file operand.
               Operands: one or more file paths.
               Options: -h (do not follow symlinks), -i (brief classification).
               Behavior: inspect stat/lstat metadata (directory, symlink, FIFO, device, empty) and magic header bytes (ELF, shell script, text, data).
               Exit status: 0 on success, >0 on invalid option or fatal error.
               Safety: bounded header read buffer with zero assumptions on untrusted magic bytes. */
    }

    requirement def <'POSIX-2024-XCU-FIND'> XcuFindUtility {
        @NormativeRef {
            'standard' = "IEEE Std 1003.1-2024";
            volume = "XCU";
            clause = "find";
            normType = "shall";
        }
        doc /* Walk directory hierarchies and evaluate predicate expressions on each entry.
               Operands: path... [expression].
               Options: -H, -L, -P; primaries -name, -type, -size, -print, -print0, -exec, -maxdepth; operators -a, -o, !.
               Behavior: default action is -print when no action primary is specified; support fnmatch-based -name matching.
               Exit status: 0 on success, >0 if any directory cannot be accessed or expression is invalid.
               Safety: formally verify classifyFindPredicate and bound traversal depth against symlink loops. */
    }

    requirement def <'POSIX-2024-XCU-FOLD'> XcuFoldUtility {
        @NormativeRef {
            'standard' = "IEEE Std 1003.1-2024";
            volume = "XCU";
            clause = "fold";
            normType = "shall";
        }
        doc /* Wrap input lines so no output line exceeds the specified column width.
               Operands: optional file paths (stdin when omitted).
               Options: -b (count bytes rather than columns), -s (break at last blank within width), -w width (default 80).
               Behavior: insert newline breaks at computed offsets preserving input content verbatim.
               Exit status: 0 on success, >0 on invalid width or I/O error.
               Safety: formally verify computeFoldBreak always returns an offset <= width and handles zero/null input. */
    }

    requirement def <'POSIX-2024-XCU-GENCAT'> XcuGencatUtility {
        @NormativeRef {
            'standard' = "IEEE Std 1003.1-2024";
            volume = "XCU";
            clause = "gencat";
            normType = "shall";
        }
        doc /* Compile POSIX message catalog source files into a formatted catalog file readable by catopen and catgets.
               Operands: catfile msgfile... (stdin if msgfile is '-').
               Options: none beyond standard operand handling.
               Behavior: process $set, $delset, $quote, comment, and message number lines; merge updates into existing catfile.
               Exit status: 0 on success, >0 on syntax error or file I/O failure.
               Safety: formally verify parseGencatLine under ESBMC with bounded line scanning and null safety. */
    }

    requirement def <'POSIX-2024-XCU-GETCONF'> XcuGetconfUtility {
        @NormativeRef {
            'standard' = "IEEE Std 1003.1-2024";
            volume = "XCU";
            clause = "getconf";
            normType = "shall";
        }
        doc /* Write POSIX.1-2024 system, string, and pathname configuration values to standard output.
               Operands: system_var or path_var pathname.
               Options: -v specification (compilation environment selector).
               Behavior: query sysconf, confstr, and pathconf; print 'undefined' when valid variable has no limit.
               Exit status: 0 on success, >0 on unknown variable, missing pathname, or query error.
               Safety: formally verify classifyGetconfVar maps variables deterministically across Sysconf, Confstr, and Pathconf families. */
    }

    requirement def <'POSIX-2024-XCU-GETTEXT'> XcuGettextUtility {
        @NormativeRef {
            'standard' = "IEEE Std 1003.1-2024";
            volume = "XCU";
            clause = "gettext";
            normType = "shall";
        }
        doc /* Retrieve and print a localized message string via the libintl interface.
               Operands: [textdomain] msgid.
               Options: -d textdomain, -e (expand escape sequences), -n (suppress trailing newline in -s mode), -s (echo-like mode).
               Behavior: invoke gettext() or dgettext() using C/POSIX passthrough semantics when no catalog exists.
               Exit status: 0 on success, >0 on missing operand or write error.
               Safety: formally verify expandGettextEscapes guarantees bounded output and null termination. */
    }

    requirement def <'POSIX-2024-XCU-GREP'> XcuGrepUtility {
        @NormativeRef {
            'standard' = "IEEE Std 1003.1-2024";
            volume = "XCU";
            clause = "grep";
            normType = "shall";
        }
        doc /* Search input files for lines matching a regular expression or fixed string pattern.
               Operands: pattern [file...].
               Options: -E (extended), -F (fixed), -c (count), -i (ignore case), -l (list matching files), -n (line numbers), -q (quiet), -s (suppress errors), -v (invert match), -e pattern, -f file.
               Behavior: prefix output lines with filename when multiple files are searched; support stdin when omitted or '-'.
               Exit status: 0 if a match is found, 1 if no match is found, >1 on error.
               Safety: formally verify matchSimpleRegex bounds recursion depth and scan length with zero UB. */
    }

    requirement def <'POSIX-2024-XCU-HEAD'> XcuHeadUtility {
        @NormativeRef {
            'standard' = "IEEE Std 1003.1-2024";
            volume = "XCU";
            clause = "head";
            normType = "shall";
        }
        doc /* Copy the first N lines of each input file to standard output.
               Operands: optional file paths (stdin when omitted or '-').
               Options: -n number (line count, default 10).
               Behavior: print "==> file <==" headers when multiple file operands are supplied.
               Exit status: 0 on success, >0 on invalid count or I/O error.
               Safety: validate numeric line count without overflow and use bounded read buffers. */
    }

    requirement def <'POSIX-2024-XCU-ICONV'> XcuIconvUtility {
        @NormativeRef {
            'standard' = "IEEE Std 1003.1-2024";
            volume = "XCU";
            clause = "iconv";
            normType = "shall";
        }
        doc /* Convert character encoding of input files between supported codesets.
               Operands: optional file paths (stdin when omitted or '-').
               Options: -f fromcode, -t tocode, -l (list supported codesets), -c (omit invalid sequences), -s (suppress warnings).
               Behavior: invoke iconv_open(), iconv(), and iconv_close() with streaming buffer management handling E2BIG and EINVAL.
               Exit status: 0 on success, >0 on unsupported codeset or conversion error.
               Safety: formally verify isSupportedIconvCodeset rejects null and unknown encoding names. */
    }

    requirement def <'POSIX-2024-XCU-ID'> XcuIdUtility {
        @NormativeRef {
            'standard' = "IEEE Std 1003.1-2024";
            volume = "XCU";
            clause = "id";
            normType = "shall";
        }
        doc /* Print real and effective user and group identities and supplementary groups.
               Operands: optional user name.
               Options: -u (effective user), -g (effective group), -G (all groups), -n (print name instead of ID), -r (print real ID).
               Behavior: query getuid/geteuid/getgid/getegid/getgroups and resolve names via passwd/group databases.
               Exit status: 0 on success, >0 on unknown user or invalid option combination.
               Safety: bound supplementary group array size and handle missing passwd/group entries safely. */
    }

    requirement def <'POSIX-2024-XCU-JOIN'> XcuJoinUtility {
        @NormativeRef {
            'standard' = "IEEE Std 1003.1-2024";
            volume = "XCU";
            clause = "join";
            normType = "shall";
        }
        doc /* Perform a relational equijoin on two sorted text files using a specified field key.
               Operands: file1 file2 (either may be '-' for stdin).
               Options: -a filenum, -e string, -o list, -t char, -v filenum, -1 field, -2 field.
               Behavior: emit joined lines matching key fields, include unpairable lines when -a/-v requested, and substitute -e string for missing output fields.
               Exit status: 0 on success, >0 on invalid option or I/O error.
               Safety: formally verify extractJoinField and parseJoinOutToken under ESBMC with bounded scans. */
    }

    requirement def <'POSIX-2024-XCU-KILL'> XcuKillUtility {
        @NormativeRef {
            'standard' = "IEEE Std 1003.1-2024";
            volume = "XCU";
            clause = "kill";
            normType = "shall";
        }
        doc /* Send a signal to specified processes or list supported signal names.
               Operands: pid... (or exit_status with -l).
               Options: -s signal_name, -l [exit_status].
               Behavior: resolve signal names via str2sig/sig2str and invoke kill() syscall for each target process ID.
               Exit status: 0 on success, >0 on unknown signal, invalid PID, or permission failure.
               Safety: validate numeric PID parsing and reject unknown signal names cleanly. */
    }

    requirement def <'POSIX-2024-XCU-LINK'> XcuLinkUtility {
        @NormativeRef {
            'standard' = "IEEE Std 1003.1-2024";
            volume = "XCU";
            clause = "link";
            normType = "shall";
        }
        doc /* Create a new hard link to an existing file via the link() system call.
               Operands: file1 file2.
               Options: none beyond '--' operand delimiter.
               Behavior: require exactly two operands and call link(file1, file2) directly without directory recursion.
               Exit status: 0 on success, >0 on wrong operand count or link() error.
               Safety: check operand count strictly and report errno diagnostics to stderr. */
    }

    requirement def <'POSIX-2024-XCU-LN'> XcuLnUtility {
        @NormativeRef {
            'standard' = "IEEE Std 1003.1-2024";
            volume = "XCU";
            clause = "ln";
            normType = "shall";
        }
        doc /* Create hard or symbolic links between files.
               Operands: source_file target_file or source_file... target_dir.
               Options: -f (remove existing destination), -s (create symbolic link), -L/-P (hard link symlink target control).
               Behavior: invoke link() for hard links and symlink() for symbolic links; unlink existing destination when -f is set.
               Exit status: 0 on success, >0 on invalid operands or link failure.
               Safety: bound target path formatting and guard against truncation. */
    }

    requirement def <'POSIX-2024-XCU-LOCALE'> XcuLocaleUtility {
        @NormativeRef {
            'standard' = "IEEE Std 1003.1-2024";
            volume = "XCU";
            clause = "locale";
            normType = "shall";
        }
        doc /* Write information about the current locale, available locales, or charmaps.
               Operands: optional locale keyword names.
               Options: -a (list available locales), -m (list available charmaps), -c (write category name), -k (write keyword=value).
               Behavior: report LANG and LC_* values when no operands given; resolve keywords via nl_langinfo().
               Exit status: 0 on success, >0 on unknown keyword or invalid option.
               Safety: formally verify lookupLocaleKeyword maps supported keywords deterministically and rejects null/unknown names. */
    }

    requirement def <'POSIX-2024-XCU-LOCALEDEF'> XcuLocaledefUtility {
        @NormativeRef {
            'standard' = "IEEE Std 1003.1-2024";
            volume = "XCU";
            clause = "localedef";
            normType = "shall";
        }
        doc /* Compile a locale definition source file and charmap into a VictoriOS locale artifact.
               Operands: name (output locale artifact path).
               Options: -c (force output on warnings), -f charmap, -i inputfile, -u codeset.
               Behavior: scan LC_CTYPE, LC_NUMERIC, LC_TIME, LC_COLLATE, LC_MONETARY, and LC_MESSAGES sections and write compiled metadata.
               Exit status: 0 on success, >0 on missing input or write failure.
               Safety: formally verify isLocaledefSectionHeader bounds prefix checks and rejects null inputs. */
    }

    requirement def <'POSIX-2024-XCU-LOGGER'> XcuLoggerUtility {
        @NormativeRef {
            'standard' = "IEEE Std 1003.1-2024";
            volume = "XCU";
            clause = "logger";
            normType = "shall";
        }
        doc /* Write a log message entry to the system log facility.
               Operands: optional message words (reads stdin when omitted).
               Options: -i (log process ID), -s (also write to stderr), -p priority (facility.level), -t tag.
               Behavior: invoke openlog/syslog/closelog and append entry to /var/log/messages.
               Exit status: 0 on success, >0 on invalid option or I/O failure.
               Safety: formally verify parseLoggerSeverity always returns a severity integer in [0, 7]. */
    }

    requirement def <'POSIX-2024-XCU-LOGNAME'> XcuLognameUtility {
        @NormativeRef {
            'standard' = "IEEE Std 1003.1-2024";
            volume = "XCU";
            clause = "logname";
            normType = "shall";
        }
        doc /* Write the current user's login name to standard output.
               Operands: none.
               Options: none beyond '--'.
               Behavior: resolve via getlogin() or fall back to passwd entry for getuid() when no controlling tty entry exists.
               Exit status: 0 on success, >0 on lookup or write error.
               Safety: check for null return from getlogin() and getpwuid() before printing. */
    }

    requirement def <'POSIX-2024-XCU-LP'> XcuLpUtility {
        @NormativeRef {
            'standard' = "IEEE Std 1003.1-2024";
            volume = "XCU";
            clause = "lp";
            normType = "shall";
        }
        doc /* Queue one or more files or stdin to the local print spooler under /var/spool/lp.
               Operands: optional file paths ('-' selects stdin).
               Options: -c (copy file immediately), -d dest, -n copies, -t title.
               Behavior: write spooled job data and metadata file; print "request id is <dest>-<id> (1 file(s))".
               Exit status: 0 on success, >0 on unreadable input or spool creation failure.
               Safety: formally verify clampLpCopies bounds copy count to [1, 1000] and formatLpJobPath always null-terminates. */
    }

    requirement def <'POSIX-2024-XCU-LS'> XcuLsUtility {
        @NormativeRef {
            'standard' = "IEEE Std 1003.1-2024";
            volume = "XCU";
            clause = "ls";
            normType = "shall";
        }
        doc /* List directory contents and file metadata.
               Operands: optional file or directory paths (default '.').
               Options: -a, -A, -d, -F, -l, -n, -r, -R, -S, -t, -1.
               Behavior: sort entries lexicographically by default and format POSIX mode strings, link counts, owners, sizes, timestamps, and names in -l mode.
               Exit status: 0 on success, >0 if any operand cannot be accessed.
               Safety: formally verify formatLsMode writes exactly 10 mode chars plus null terminator for any uint32_t mode. */
    }

    requirement def <'POSIX-2024-XCU-M4'> XcuM4Utility {
        @NormativeRef {
            'standard' = "IEEE Std 1003.1-2024";
            volume = "XCU";
            clause = "m4";
            normType = "shall";
        }
        doc /* Perform POSIX macro expansion on input text files or stdin.
               Operands: optional input file paths ('-' selects stdin).
               Options: -D name[=val], -U name, -s (synclines).
               Behavior: implement define, undefine, ifdef, ifelse, include, sinclude, divert, undivert, eval, dnl, changequote, changecom, decr, incr, index, len, shift, substr, translit, and m4wrap.
               Exit status: 0 on success, >0 on missing file, invalid expression, or syntax error.
               Safety: formally verify evalM4Expr, translitM4, and substrM4 with bounded recursion and zero division-by-zero UB. */
    }

    requirement def <'POSIX-2024-XCU-MAN'> XcuManUtility {
        @NormativeRef {
            'standard' = "IEEE Std 1003.1-2024";
            volume = "XCU";
            clause = "man";
            normType = "shall";
        }
        doc /* Locate, format, and display manual pages from the configured MANPATH.
               Operands: name... (manual page entry names).
               Options: -k keyword (apropos search), optional section number.
               Behavior: resolve /usr/share/man/man1/<name>.1 via /etc/man.conf and format through nroff and pager.
               Exit status: 0 on success, >0 when requested manual page is not found or formatting fails.
               Safety: formally verify MdocParser token splitting, standard resolution, and line-wrap bounds. */
    }

    requirement def <'POSIX-2024-XCU-MKDIR'> XcuMkdirUtility {
        @NormativeRef {
            'standard' = "IEEE Std 1003.1-2024";
            volume = "XCU";
            clause = "mkdir";
            normType = "shall";
        }
        doc /* Create one or more directories with optional intermediate parents and permissions.
               Operands: dir... (one or more directory paths).
               Options: -m mode (permission bits), -p (create missing parent directories without failing if existing).
               Behavior: call mkdir() applying umask unless -m is specified; ignore EEXIST when -p is given and target is a directory.
               Exit status: 0 on success, >0 on invalid mode or directory creation failure.
               Safety: validate mode parsing via parseChmodMode and bound path buffers. */
    }

    requirement def <'POSIX-2024-XCU-MKFIFO'> XcuMkfifoUtility {
        @NormativeRef {
            'standard' = "IEEE Std 1003.1-2024";
            volume = "XCU";
            clause = "mkfifo";
            normType = "shall";
        }
        doc /* Create named pipe (FIFO) special files.
               Operands: file... (one or more FIFO paths).
               Options: -m mode (permission bits, default 0666 modified by umask).
               Behavior: call mkfifo() for each operand and emit diagnostics on failure.
               Exit status: 0 on success, >0 on invalid mode or mkfifo error.
               Safety: validate mode parsing strictly and check every syscall return value. */
    }

    requirement def <'POSIX-2024-XCU-MORE'> XcuMoreUtility {
        @NormativeRef {
            'standard' = "IEEE Std 1003.1-2024";
            volume = "XCU";
            clause = "more";
            normType = "shall";
        }
        doc /* Display text files or stdin one screenful at a time on terminal output.
               Operands: optional file paths (stdin when omitted).
               Options: -n lines (lines per screen), -e (exit at EOF), -s (squeeze blank lines).
               Behavior: pass through directly when stdout is not a tty; paginate cleanly when interactive.
               Exit status: 0 on success, >0 on unreadable input file or option error.
               Safety: bound line buffers and handle non-blocking or short reads without truncation. */
    }

    requirement def <'POSIX-2024-XCU-MV'> XcuMvUtility {
        @NormativeRef {
            'standard' = "IEEE Std 1003.1-2024";
            volume = "XCU";
            clause = "mv";
            normType = "shall";
        }
        doc /* Move or rename files and directories.
               Operands: source_file target_file or source_file... target_dir.
               Options: -f (do not prompt before overwrite), -i (prompt before overwrite).
               Behavior: call rename() first; fall back to copy-and-unlink across filesystems if EXDEV is returned.
               Exit status: 0 on success, >0 on missing source, permission failure, or I/O error.
               Safety: bound destination path construction and never unlink source unless copy fully succeeds. */
    }

    requirement def <'POSIX-2024-XCU-NGETTEXT'> XcuNgettextUtility {
        @NormativeRef {
            'standard' = "IEEE Std 1003.1-2024";
            volume = "XCU";
            clause = "ngettext";
            normType = "shall";
        }
        doc /* Retrieve and print a singular or plural localized message via libintl.
               Operands: [textdomain] msgid msgid-plural count.
               Options: -d textdomain, -e (expand escape sequences).
               Behavior: parse non-negative integer count and invoke ngettext() or dngettext() with C/POSIX passthrough semantics.
               Exit status: 0 on success, >0 on invalid count, missing operand, or write error.
               Safety: formally verify parseNgettextCount rejects non-digits, negatives, and counts above 999999999. */
    }

    requirement def <'POSIX-2024-XCU-NOHUP'> XcuNohupUtility {
        @NormativeRef {
            'standard' = "IEEE Std 1003.1-2024";
            volume = "XCU";
            clause = "nohup";
            normType = "shall";
        }
        doc /* Invoke a utility immune to hangup (SIGHUP) signals.
               Operands: utility [argument...].
               Options: none beyond '--'.
               Behavior: ignore SIGHUP, redirect stdout to nohup.out if it is a tty, redirect stderr to stdout if it is a tty, and call execvp().
               Exit status: 126 if not executable, 127 if not found or internal error, otherwise utility exit status.
               Safety: check open/dup2 return values and never leave partially redirected descriptors on error. */
    }

    requirement def <'POSIX-2024-XCU-NROFF'> XcuNroffUtility {
        @NormativeRef {
            'standard' = "IEEE Std 1003.1-2024";
            volume = "XCU";
            clause = "man";
            normType = "shall";
        }
        doc /* Format FreeBSD mdoc(7) manual page sources into wrapped plain text for man(1).
               Operands: optional input file path (stdin when omitted).
               Options: -mandoc (macro package selector).
               Behavior: parse .Dd, .Dt, .Os, .Sh, .Nm, .Nd, .Op, .Fl, .Ar, .Bl/.It/.El, .Bd/.Ed, .Ex, .St, and inline macros; wrap prose at 72 columns and flush output cleanly.
               Exit status: 0 on success, >0 on unreadable input file.
               Safety: formally verify splitMdocTokens, resolveMdocStandard, isMdocInlineMacro, isMdocPunct, and computeWrapBreak under ESBMC. */
    }

    requirement def <'POSIX-2024-XCU-OD'> XcuOdUtility {
        @NormativeRef {
            'standard' = "IEEE Std 1003.1-2024";
            volume = "XCU";
            clause = "od";
            normType = "shall";
        }
        doc /* Dump file contents in octal, decimal, hexadecimal, or character representations.
               Operands: optional file paths (stdin when omitted).
               Options: -A base (d/o/x/n address radix), -t type (a/c/d/o/u/x with optional byte width), -N count, -j skip, -v (do not suppress duplicate lines).
               Behavior: emit aligned address offsets followed by formatted values and trailing total byte offset.
               Exit status: 0 on success, >0 on invalid option or I/O error.
               Safety: use fixed-size read buffers and bounds-check skip/count arithmetic against overflow. */
    }

    requirement def <'POSIX-2024-XCU-PASTE'> XcuPasteUtility {
        @NormativeRef {
            'standard' = "IEEE Std 1003.1-2024";
            volume = "XCU";
            clause = "paste";
            normType = "shall";
        }
        doc /* Merge corresponding or subsequent lines of input files separated by delimiters.
               Operands: one or more file paths ('-' selects stdin).
               Options: -d list (cycling delimiter characters, default tab), -s (serial mode per file).
               Behavior: read one line per file per output row in parallel mode or join all lines per file in serial mode.
               Exit status: 0 on success, >0 on unreadable file or invalid option.
               Safety: bound open file list count and close all file handles cleanly before exit. */
    }

    requirement def <'POSIX-2024-XCU-PATCH'> XcuPatchUtility {
        @NormativeRef {
            'standard' = "IEEE Std 1003.1-2024";
            volume = "XCU";
            clause = "patch";
            normType = "shall";
        }
        doc /* Apply unified diff patch hunks to target text files.
               Operands: optional target file path.
               Options: -p num (strip leading path components), -i patchfile, -R (reverse), -N (ignore already applied), -o outfile.
               Behavior: parse ---/+++ headers and @@ -a,b +c,d @@ hunk headers; verify context lines and emit updated output.
               Exit status: 0 if all hunks apply, 1 if some hunks fail, >1 on fatal error.
               Safety: formally verify parseUnifiedHunkHeader detects invalid syntax and unsigned 32-bit overflow. */
    }

    requirement def <'POSIX-2024-XCU-PATHCHK'> XcuPathchkUtility {
        @NormativeRef {
            'standard' = "IEEE Std 1003.1-2024";
            volume = "XCU";
            clause = "pathchk";
            normType = "shall";
        }
        doc /* Check pathname validity and POSIX portability limits.
               Operands: one or more pathname strings.
               Options: -p (check POSIX portable filename character set and _POSIX_PATH_MAX/_POSIX_NAME_MAX), -P (reject empty names and leading hyphens).
               Behavior: inspect every path component against length, character set, and leading-hyphen rules; emit diagnostics on stderr.
               Exit status: 0 if all pathnames are valid, >0 if any check fails.
               Safety: formally verify validatePathName under ESBMC for null safety and strict bounds. */
    }

    requirement def <'POSIX-2024-XCU-PAX'> XcuPaxUtility {
        @NormativeRef {
            'standard' = "IEEE Std 1003.1-2024";
            volume = "XCU";
            clause = "pax";
            normType = "shall";
        }
        doc /* Read, write, list, and copy portable ustar and pax archives.
               Operands: optional patterns (read/list) or source files and target directory (write/copy).
               Options: -r (read), -w (write), -f archive, -x ustar|pax, -v (verbose), -p string, -s replstr.
               Behavior: compute and verify 512-byte ustar header checksums, octal metadata fields, and path substitution rules.
               Exit status: 0 on success, >0 on corrupt archive, checksum mismatch, or I/O error.
               Safety: formally verify computeUstarChecksum, formatOctalField, parseOctalField, and applyPaxSubst under ESBMC. */
    }

    requirement def <'POSIX-2024-XCU-PR'> XcuPrUtility {
        @NormativeRef {
            'standard' = "IEEE Std 1003.1-2024";
            volume = "XCU";
            clause = "pr";
            normType = "shall";
        }
        doc /* Format and paginate text files for printing with optional headers and columns.
               Operands: optional file paths (stdin when omitted).
               Options: +page, -columns, -a, -d, -h header, -l lines, -m, -n, -o offset, -s sep, -t, -w width.
               Behavior: paginate into header/body/footer blocks honoring page start, column count, width, and numbering.
               Exit status: 0 on success, >0 on invalid specification or I/O error.
               Safety: formally verify parsePrPageSpec rejects null, zero, and malformed page/column specifications. */
    }

    requirement def <'POSIX-2024-XCU-PRINTF'> XcuPrintfUtility {
        @NormativeRef {
            'standard' = "IEEE Std 1003.1-2024";
            volume = "XCU";
            clause = "printf";
            normType = "shall";
        }
        doc /* Format and write arguments according to a POSIX format string.
               Operands: format [argument...].
               Options: none beyond '--' operand delimiter.
               Behavior: support %, c, s, d, i, u, o, x, X, b conversions, flags (-, 0, +), width, precision, backslash escapes, and format reuse across extra arguments.
               Exit status: 0 on success, >0 on invalid conversion, numeric error, or write failure.
               Safety: formally verify parsePrintfSpec bounds width/precision (<= 4096) and rejects invalid specifiers. */
    }

    requirement def <'POSIX-2024-XCU-PS'> XcuPsUtility {
        @NormativeRef {
            'standard' = "IEEE Std 1003.1-2024";
            volume = "XCU";
            clause = "ps";
            normType = "shall";
        }
        doc /* Report status snapshot of active processes.
               Operands: none.
               Options: -A/-e (all processes), -f (full format), -l (long format), -o format, -p pidlist, -u userlist.
               Behavior: enumerate process entries from /proc and format PID, PPID, UID/USER, state, and command columns.
               Exit status: 0 on success, >0 on invalid option or /proc access failure.
               Safety: bound /proc directory scan and handle disappearing process entries cleanly. */
    }

    requirement def <'POSIX-2024-XCU-PWD'> XcuPwdUtility {
        @NormativeRef {
            'standard' = "IEEE Std 1003.1-2024";
            volume = "XCU";
            clause = "pwd";
            normType = "shall";
        }
        doc /* Write the absolute pathname of the current working directory.
               Operands: none.
               Options: -L (logical path from PWD if valid), -P (physical path without symlinks, via getcwd).
               Behavior: validate logical PWD matches current inode under -L; always resolve canonical path under -P.
               Exit status: 0 on success, >0 on getcwd failure or write error.
               Safety: use PATH_MAX-bounded buffer and check getcwd null return. */
    }

    requirement def <'POSIX-2024-XCU-READLINK'> XcuReadlinkUtility {
        @NormativeRef {
            'standard' = "IEEE Std 1003.1-2024";
            volume = "XCU";
            clause = "readlink";
            normType = "shall";
        }
        doc /* Write the target pathname of a symbolic link to standard output.
               Operands: file (symlink path).
               Options: -f (canonicalize via realpath), -n (omit trailing newline).
               Behavior: call readlink() (or realpath() when -f is set) and print result.
               Exit status: 0 on success, >0 if operand is not a symlink or readlink fails.
               Safety: explicitly null-terminate readlink buffer and reject truncated targets. */
    }

    requirement def <'POSIX-2024-XCU-REALPATH'> XcuRealpathUtility {
        @NormativeRef {
            'standard' = "IEEE Std 1003.1-2024";
            volume = "XCU";
            clause = "realpath";
            normType = "shall";
        }
        doc /* Resolve and print the canonical absolute pathname of each operand.
               Operands: pathname... (one or more paths).
               Options: -e (all components must exist), -E (default missing-last tolerance).
               Behavior: call realpath(path, buf) and emit resolved path followed by newline.
               Exit status: 0 on success, >0 if resolution fails.
               Safety: check realpath null return and use PATH_MAX-bounded output buffer. */
    }

    requirement def <'POSIX-2024-XCU-RM'> XcuRmUtility {
        @NormativeRef {
            'standard' = "IEEE Std 1003.1-2024";
            volume = "XCU";
            clause = "rm";
            normType = "shall";
        }
        doc /* Remove directory entries and optionally recurse into directory hierarchies.
               Operands: file... (one or more paths).
               Options: -f (ignore nonexistent files and never prompt), -i (prompt before removal), -R/-r (recursive).
               Behavior: refuse to remove '.' or '..'; call unlink() for files and rmdir() after emptying directories under -R.
               Exit status: 0 on success, >0 on removal error (unless suppressed by -f for ENOENT).
               Safety: bound recursion depth and never follow symbolic links during recursive deletion. */
    }

    requirement def <'POSIX-2024-XCU-RMDIR'> XcuRmdirUtility {
        @NormativeRef {
            'standard' = "IEEE Std 1003.1-2024";
            volume = "XCU";
            clause = "rmdir";
            normType = "shall";
        }
        doc /* Remove empty directories specified as operands.
               Operands: dir... (one or more directory paths).
               Options: -p (remove empty parent directories along each path).
               Behavior: call rmdir() on each directory; when -p is set, strip final component repeatedly until root or failure.
               Exit status: 0 on success, >0 if any directory is non-empty or cannot be removed.
               Safety: bound parent stripping loop by pathname length. */
    }

    requirement def <'POSIX-2024-XCU-SED'> XcuSedUtility {
        @NormativeRef {
            'standard' = "IEEE Std 1003.1-2024";
            volume = "XCU";
            clause = "sed";
            normType = "shall";
        }
        doc /* Transform input text streams using line-oriented editing commands.
               Operands: script [file...].
               Options: -n (suppress default pattern space printing), -e script, -f script_file, -E (extended regex).
               Behavior: parse numeric/$ address ranges and execute p, d, s, q, a, i, c, y, and = commands.
               Exit status: 0 on success, >0 on syntax error or I/O failure.
               Safety: formally verify parseSedCommandHeader and matchSimpleRegex under ESBMC with bounded scans. */
    }

    requirement def <'POSIX-2024-XCU-SH'> XcuShUtility {
        @NormativeRef {
            'standard' = "IEEE Std 1003.1-2024";
            volume = "XCU";
            clause = "Sec. 2 / sh";
            normType = "shall";
        }
        doc /* Provide the sovereign POSIX.1-2024 (Issue 8) command interpreter shell.
               Operands: optional command_file [argument...] (reads stdin when omitted).
               Options: -c command_string, -s, -i, -e, -u, -x, -o pipefail, and standard POSIX set flags.
               Behavior: support pipelines, redirections (>, >>, <, <<, >&, <&), Issue 8 $'...' ANSI-C quoting, read -d, parameter expansion, arithmetic expansion, subshells, functions, traps, control flow, and all special built-ins.
               Exit status: exit status of last executed command, 126 if non-executable, 127 if not found.
               Safety: formally verify lexShellLine, decodeAnsiCString, evalShellArith, parseParamExpansion, and isPosixSpecialBuiltin under ESBMC and libFuzzer. */
    }

    requirement def <'POSIX-2024-XCU-SLEEP'> XcuSleepUtility {
        @NormativeRef {
            'standard' = "IEEE Std 1003.1-2024";
            volume = "XCU";
            clause = "sleep";
            normType = "shall";
        }
        doc /* Suspend execution for at least the specified interval in seconds.
               Operands: time (non-negative numeric duration).
               Options: none beyond '--'.
               Behavior: parse non-negative integer or fractional seconds and call nanosleep() safely.
               Exit status: 0 on completion, >0 on invalid duration or missing operand.
               Safety: validate numeric parsing against negative, NaN, and overflow values. */
    }

    requirement def <'POSIX-2024-XCU-SORT'> XcuSortUtility {
        @NormativeRef {
            'standard' = "IEEE Std 1003.1-2024";
            volume = "XCU";
            clause = "sort";
            normType = "shall";
        }
        doc /* Sort, merge, or verify line ordering across one or more text files.
               Operands: optional file paths (stdin when omitted or '-').
               Options: -b, -c, -d, -f, -k keydef, -m, -n, -o output, -r, -t sep, -u.
               Behavior: sort lines stably by key field(s); under -c exit 1 on first out-of-order pair.
               Exit status: 0 on success/sorted, 1 if unsorted under -c, >1 on error.
               Safety: bound line buffer allocations and check comparator transitivity and bounds. */
    }

    requirement def <'POSIX-2024-XCU-SPLIT'> XcuSplitUtility {
        @NormativeRef {
            'standard' = "IEEE Std 1003.1-2024";
            volume = "XCU";
            clause = "split";
            normType = "shall";
        }
        doc /* Split an input file into fixed-size line or byte output pieces.
               Operands: [file [prefix]] (defaults: stdin and 'x').
               Options: -a suffix_length, -b n[k|m], -l line_count (default 1000).
               Behavior: create sequential output files named <prefix><suffix> closing each chunk before opening the next.
               Exit status: 0 on success, >0 on invalid count, exhausted suffix space, or I/O error.
               Safety: validate suffix length and chunk size against zero and integer overflow. */
    }

    requirement def <'POSIX-2024-XCU-STTY'> XcuSttyUtility {
        @NormativeRef {
            'standard' = "IEEE Std 1003.1-2024";
            volume = "XCU";
            clause = "stty";
            normType = "shall";
        }
        doc /* Display or modify terminal line discipline settings via termios.
               Operands: optional setting keywords (raw, -raw, echo, -echo, icanon, -icanon, sane).
               Options: -a (display all current settings), -g (machine-readable output).
               Behavior: invoke tcgetattr() and tcsetattr() on stdin descriptor.
               Exit status: 0 on success, >0 on invalid setting or termios failure.
               Safety: check isatty/tcgetattr errors cleanly before altering terminal flags. */
    }

    requirement def <'POSIX-2024-XCU-TAIL'> XcuTailUtility {
        @NormativeRef {
            'standard' = "IEEE Std 1003.1-2024";
            volume = "XCU";
            clause = "tail";
            normType = "shall";
        }
        doc /* Copy the last lines or bytes of a file to standard output.
               Operands: optional file paths (stdin when omitted or '-').
               Options: -n [+|-]number (lines, default 10), -c [+|-]number (bytes), -f (follow appended data).
               Behavior: support tail-from-end and leading '+' offset-from-start modes.
               Exit status: 0 on success, >0 on invalid count or I/O error.
               Safety: use bounded ring buffer for line/byte retention without unbounded memory growth. */
    }

    requirement def <'POSIX-2024-XCU-TEE'> XcuTeeUtility {
        @NormativeRef {
            'standard' = "IEEE Std 1003.1-2024";
            volume = "XCU";
            clause = "tee";
            normType = "shall";
        }
        doc /* Duplicate standard input to standard output and zero or more output files.
               Operands: optional output file paths.
               Options: -a (append rather than truncate), -i (ignore SIGINT).
               Behavior: continue writing to remaining destinations if one output file fails to open or write.
               Exit status: 0 if all writes succeed, >0 if any file fails.
               Safety: bound output descriptor array and handle short writes cleanly. */
    }

    requirement def <'POSIX-2024-XCU-TEST'> XcuTestUtility {
        @NormativeRef {
            'standard' = "IEEE Std 1003.1-2024";
            volume = "XCU";
            clause = "test";
            normType = "shall";
        }
        doc /* Evaluate file, string, integer, and logical conditional expressions (including '[' alias).
               Operands: expression tokens (ending with ']' when invoked as '[').
               Options: none (operators -e, -f, -d, -r, -w, -x, -s, -L, -z, -n, =, !=, -eq, -ne, -lt, -le, -gt, -ge, !, -a, -o).
               Behavior: return 0 when expression evaluates true, 1 when false, >1 on syntax or integer error.
               Exit status: 0 true, 1 false, >1 error.
               Safety: formally verify evalTestBinaryOp rejects non-integer operands on numeric comparisons and handles null safely. */
    }

    requirement def <'POSIX-2024-XCU-TIME'> XcuTimeUtility {
        @NormativeRef {
            'standard' = "IEEE Std 1003.1-2024";
            volume = "XCU";
            clause = "time";
            normType = "shall";
        }
        doc /* Execute a utility and report elapsed real, user, and system CPU times to stderr.
               Operands: utility [argument...].
               Options: -p (portable POSIX output format: real/user/sys lines).
               Behavior: measure monotonic wall time and child rusage via clock_gettime/wait4; preserve child exit status.
               Exit status: 126 if not executable, 127 if not found, otherwise utility exit status.
               Safety: handle EINTR on wait and guard negative duration deltas cleanly. */
    }

    requirement def <'POSIX-2024-XCU-TOUCH'> XcuTouchUtility {
        @NormativeRef {
            'standard' = "IEEE Std 1003.1-2024";
            volume = "XCU";
            clause = "touch";
            normType = "shall";
        }
        doc /* Change file access and modification timestamps or create missing empty files.
               Operands: file... (one or more file paths).
               Options: -a (access time only), -m (modification time only), -c (do not create missing files), -r ref_file, -t time.
               Behavior: call utimensat() to update timestamps; create file with mode 0666 masked by umask unless -c is specified.
               Exit status: 0 on success, >0 on invalid timestamp or syscall error.
               Safety: validate timestamp field ranges strictly before calling utimensat(). */
    }

    requirement def <'POSIX-2024-XCU-TR'> XcuTrUtility {
        @NormativeRef {
            'standard' = "IEEE Std 1003.1-2024";
            volume = "XCU";
            clause = "tr";
            normType = "shall";
        }
        doc /* Translate, squeeze, or delete characters read from standard input.
               Operands: string1 [string2].
               Options: -c/-C (complement set1), -d (delete chars in set1), -s (squeeze repeated chars).
               Behavior: expand character ranges, backslash/octal escapes, and POSIX classes ([:lower:], [:upper:], [:digit:], [:space:]).
               Exit status: 0 on success, >0 on invalid option or missing required set.
               Safety: formally verify expandTrSet bounds output buffer writes with zero out-of-bounds access. */
    }

    requirement def <'POSIX-2024-XCU-TRUE'> XcuTrueUtility {
        @NormativeRef {
            'standard' = "IEEE Std 1003.1-2024";
            volume = "XCU";
            clause = "true";
            normType = "shall";
        }
        doc /* Return a zero (successful) exit status unconditionally.
               Operands: none (arguments ignored).
               Options: none.
               Behavior: perform no I/O and exit immediately with status 0.
               Exit status: always 0.
               Safety: pure constant exit path with zero memory allocation or I/O. */
    }

    requirement def <'POSIX-2024-XCU-TSORT'> XcuTsortUtility {
        @NormativeRef {
            'standard' = "IEEE Std 1003.1-2024";
            volume = "XCU";
            clause = "tsort";
            normType = "shall";
        }
        doc /* Perform a topological sort of directed graph node pairs from input.
               Operands: optional input file path (stdin when omitted).
               Options: none beyond '--'.
               Behavior: read whitespace-delimited (u, v) pairs, emit ordered node names, and report cycles to stderr.
               Exit status: 0 on success, >0 on odd token count, cycle error, or I/O failure.
               Safety: bound node table size and detect cycles cleanly without infinite loops. */
    }

    requirement def <'POSIX-2024-XCU-TTY'> XcuTtyUtility {
        @NormativeRef {
            'standard' = "IEEE Std 1003.1-2024";
            volume = "XCU";
            clause = "tty";
            normType = "shall";
        }
        doc /* Write the pathname of the terminal connected to standard input.
               Operands: none.
               Options: -s (silent mode; exit status only).
               Behavior: call ttyname(STDIN_FILENO); print 'not a tty' when stdin is not a terminal.
               Exit status: 0 if stdin is a tty, 1 if not a tty, >1 on error.
               Safety: check for null return from ttyname() before printing. */
    }

    requirement def <'POSIX-2024-XCU-UNAME'> XcuUnameUtility {
        @NormativeRef {
            'standard' = "IEEE Std 1003.1-2024";
            volume = "XCU";
            clause = "uname";
            normType = "shall";
        }
        doc /* Write system identification fields from uname() to standard output.
               Operands: none.
               Options: -a (all), -s (sysname, default), -n (nodename), -r (release), -v (version), -m (machine).
               Behavior: print space-separated requested fields followed by newline.
               Exit status: 0 on success, >0 on uname() or write error.
               Safety: check uname() return value before reading utsname fields. */
    }

    requirement def <'POSIX-2024-XCU-UNEXPAND'> XcuUnexpandUtility {
        @NormativeRef {
            'standard' = "IEEE Std 1003.1-2024";
            volume = "XCU";
            clause = "unexpand";
            normType = "shall";
        }
        doc /* Convert sequences of leading or all spaces into horizontal tab characters.
               Operands: optional file paths (stdin when omitted).
               Options: -a (convert all space runs, not only leading blanks), -t tablist (default 8).
               Behavior: track column alignment and emit tabs only where two or more spaces reach a tab stop.
               Exit status: 0 on success, >0 on invalid tab stop list or I/O error.
               Safety: validate tabStop > 0 to prevent modulo by zero and bound output buffers. */
    }

    requirement def <'POSIX-2024-XCU-UNIQ'> XcuUniqUtility {
        @NormativeRef {
            'standard' = "IEEE Std 1003.1-2024";
            volume = "XCU";
            clause = "uniq";
            normType = "shall";
        }
        doc /* Filter or count adjacent matching lines in sorted input.
               Operands: [input_file [output_file]].
               Options: -c (prefix occurrence count), -d (repeated lines only), -u (unique lines only), -f fields, -s chars.
               Behavior: skip configured leading fields/characters when comparing adjacent lines.
               Exit status: 0 on success, >0 on invalid option or I/O error.
               Safety: bound comparison line buffers and handle EOF without emitting spurious duplicates. */
    }

    requirement def <'POSIX-2024-XCU-UNLINK'> XcuUnlinkUtility {
        @NormativeRef {
            'standard' = "IEEE Std 1003.1-2024";
            volume = "XCU";
            clause = "unlink";
            normType = "shall";
        }
        doc /* Remove one directory entry via the unlink() system call.
               Operands: file (exact single path operand).
               Options: none beyond '--'.
               Behavior: reject missing or extra operands and call unlink(file) directly.
               Exit status: 0 on success, >0 on wrong operand count or unlink() error.
               Safety: strict operand count validation and clear stderr diagnostics. */
    }

    requirement def <'POSIX-2024-XCU-WC'> XcuWcUtility {
        @NormativeRef {
            'standard' = "IEEE Std 1003.1-2024";
            volume = "XCU";
            clause = "wc";
            normType = "shall";
        }
        doc /* Count and write newline, word, and byte counts for each input file.
               Operands: optional file paths (stdin when omitted or '-').
               Options: -l (lines), -w (words), -c (bytes), -m (characters).
               Behavior: print all three counts by default and emit a 'total' line when multiple files are supplied.
               Exit status: 0 on success, >0 on unreadable file or I/O error.
               Safety: use 64-bit unsigned counters and fixed-size streaming read buffers. */
    }

    requirement def <'POSIX-2024-XCU-WHO'> XcuWhoUtility {
        @NormativeRef {
            'standard' = "IEEE Std 1003.1-2024";
            volume = "XCU";
            clause = "who";
            normType = "shall";
        }
        doc /* Display logged-in user session records.
               Operands: none.
               Options: -q (quick count), -u (idle time), -m (current terminal).
               Behavior: inspect utmpx/session records or report current active user/tty session cleanly on single-user consoles.
               Exit status: 0 on success, >0 on invalid option or I/O error.
               Safety: bound record reads and safely handle missing utmpx files. */
    }

    requirement def <'POSIX-2024-XCU-XARGS'> XcuXargsUtility {
        @NormativeRef {
            'standard' = "IEEE Std 1003.1-2024";
            volume = "XCU";
            clause = "xargs";
            normType = "shall";
        }
        doc /* Construct and execute command lines from items read on standard input.
               Operands: [utility [argument...]] (default utility 'echo').
               Options: -0 (null-delimited items), -n number (max args per invocation), -I replstr, -s size, -t (trace).
               Behavior: fork/exec utility with batched argument vectors respecting ARG_MAX bounds.
               Exit status: 0 on success, 123 on child failure (1..125), 124 on child exit 255, 125 on signal, 126/127 on exec failure.
               Safety: bound argv array capacity and byte length strictly below ARG_MAX. */
    }
}
