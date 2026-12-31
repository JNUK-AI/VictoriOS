# Program Attack-Surface Checklist

Use this ten-domain checklist during Phase 1 of a [security-audit](../SKILL.md) review.
Check each item against the audited program under `userspace/programs/` and its hosted libraries under `userspace/libs/`.

## 1. Memory Safety and Undefined Behaviour

- Check all pointer arithmetic, slice indexing, and `std::string_view` lifetimes for dangling references.
- Confirm every `std::sort` and `std::partial_sort` comparator satisfies strict weak ordering across mixed input types.
- Check vector reallocations so references or pointers into growing vectors are never retained across `push_back`.
- Verify bitwise shifts and masks operate on unsigned types with bounded shift counts.
- Check integer arithmetic on untrusted sizes and lengths for signed or unsigned overflow before allocation.
- Confirm zero unsafe C string calls (`strcpy`, `strcat`, `sprintf`, `gets`, `scanf`).

## 2. Command, Argument, and Path Injection

- Confirm commands pass explicit argument arrays to `execvp` with no implicit shell word-splitting or globbing.
- Verify `PATH` lookups check regular file status (`S_ISREG`) and execute permission (`X_OK`) so directories never match.
- Inspect redirection parsing so filenames cannot inject extra operators or bypass permission checks.
- Confirm user input is never interpolated into shell strings passed to `/bin/sh -c`.

## 3. Filesystem, Symlink, and Time-of-Check to Time-of-Use Safety

- Enforce explicit file-size ceilings before reading configuration, history, manifest, or plugin files into memory.
- Use non-throwing `std::error_code` overloads for `std::filesystem::current_path`, `exists`, and `create_directories`.
- Normalise paths with `weakly_canonical` and guard against unintended directory traversal when resolving relative entries.
- Re-verify manifest digests on directory re-entry so modified files cannot bypass allowlist checks.
- Scope allow and revoke commands strictly to the matching directory or active manifest.

## 4. Cryptographic Pinning and Bytecode Capabilities

- Verify every executable plugin or declarative environment manifest checks a full lowercase 64-character `SHA-256` digest.
- Confirm plugins run with zero ambient authority and receive only the intersection of registered and granted capabilities.
- Validate all structured manifests (`JSON`) against strict schemas with `"additionalProperties": false`.
- Reject malformed, truncated, or oversized manifests fail-closed without mutating live process state.

## 5. Resource Exhaustion and Denial of Service

- Verify parser, evaluator, and serializer nesting limits increment monotonically across every recursive or indirect call.
- Confirm flat containers with many sibling elements do not trip nesting-depth checks falsely, while enforcing a total node budget.
- Bound directory scans, capture buffers (for example `16 MB`), token counts, loop iterations, and string pre-reservations.
- Confirm pipe producers and consumers multiplex non-blocking descriptors with `poll` to prevent deadlocks above `64 kB`.
- Confirm lexers advance their byte offset on every branch so unexpected delimiters never cause infinite loops.

## 6. Process, Descriptor, Signal, and Terminal Hygiene

- Wrap every opened pipe and file descriptor in an RAII guard (such as `FdGuard`) that closes deterministically.
- Hand off controlling-terminal foreground ownership with `tcsetpgrp` before restoring `SIGTTOU` and `SIGTTIN`, then reclaim it.
- Ignore `SIGPIPE` in interactive and command-line entry points so broken downstream pipes fail cleanly.
- Retry blocking `read`, `write`, `poll`, and `waitpid` calls on `EINTR` with bounded retry counts.
- Restore saved `termios` attributes on every exit path from raw mode, including interrupts and destructor paths.
- Disambiguate standalone `Escape` bytes cleanly and handle multi-byte Unicode continuation bytes without splitting characters.

## 7. Fail-Closed Error Handling

- Reject missing flag arguments (for example `--config` or `-c` with no value) with a non-zero exit status.
- Fail closed when an explicitly requested configuration file fails to open or fails validation.
- Reject non-integer arguments to `exit` and numeric builtins instead of silently defaulting to `0`.
- Propagate failed redirections, non-zero pipeline stages, and child signals instead of swallowing errors.
- Catch or prevent standard-library exceptions at every entry point and external boundary.

## 8. Secrets, Links, and Persisted State Hygiene

- Confirm no hardcoded passwords, tokens, keys, or private credentials appear in source, tests, or fixtures.
- Confirm no plain unencrypted HTTP links appear outside approved allowlisted fixtures.
- Verify temporary and state files (`history`, `frecency`, `allowlist`) create parent directories safely and respect `HOME`.
- Confirm diagnostic messages do not leak secret environment variable values.

## 9. Dependency Isolation and Supply Chain

- Verify `userspace/programs/` and `userspace/libs/` import zero `victorios/`, `kernel/`, `boot/`, or `herald/` headers.
- Confirm zero third-party packages were added outside in-tree hosted libraries.
- Confirm `module_dag_check` reports an acyclic dependency graph matching `ModuleDagSpec`.

## 10. Formal Proof and Traceability Soundness

- Verify every new helper and security invariant carries `@satisfies` tags within the `<= 10` leaf fan-out limit.
- Confirm `Z3` `SMT` scripts contain non-vacuous `sat` witness checks alongside every `unsat` safety property.
- Confirm `TLA+` specifications model the actual error, rollback, and descriptor-close transitions.
- Confirm `BMC` harnesses keep unwinding assertions enabled and pass vacuity probes.
