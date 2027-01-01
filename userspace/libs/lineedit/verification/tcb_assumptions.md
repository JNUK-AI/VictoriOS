# Lineedit Trusted Computing Base Assumptions

This file records the host assumptions that underpin `userspace/libs/lineedit/`.

## Host Operating System Assumptions

- The host kernel enforces `POSIX.1-2024` file descriptor semantics for `open`, `fstat`, `read`, `write`, `fsync`, and `rename`.
- `O_NONBLOCK` prevents `open` from blocking on named pipes (`FIFO`s) before `fstat` verifies `S_ISREG`.
- Atomic `rename` replaces a target state file within the same filesystem directory without exposing partial writes.
- File mode `0600` restricts history, frecency, and environment allowlist files to the owning user account on multi-user systems.
- The host terminal honours `termios` raw-mode restoration (`TCSAFLUSH`) when `PosixTerminalIo::leaveRawMode` executes.
- The host kernel protects process memory from tampering by other unprivileged users.

## Sandboxed Plugin Assumptions

- `wsbc::Runtime` enforces bytecode verification, capability narrowing, and budget limits for all loaded plugins.
- Users approve plugin `SHA-256` digests and `.vsh-env.json` manifests out of band before loading them.
- Standard exceptions thrown by plugin admission or execution are caught and converted to fail-closed error values.
