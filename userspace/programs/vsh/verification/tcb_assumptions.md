# Vsh Trusted Computing Base Assumptions

This file records the host assumptions that underpin `userspace/programs/vsh/`.

## Host Operating System Assumptions

- The host kernel enforces `POSIX.1-2024` semantics for `fork`, `execvp`, `waitpid`, `pipe`, `dup2`, `setpgid`, and `tcsetpgrp`.
- `O_CLOEXEC` and `FD_CLOEXEC` prevent pipeline and redirection descriptors from leaking across unrelated `exec` calls.
- The host user owns their `HOME` directory and configuration files. `~/.vshrc` is ignored when group-writable or world-writable.
- The host kernel isolates child process failures and delivers `SIGINT` to the foreground process group of the controlling terminal.
- External commands invoked on `PATH` execute with the current user's privileges and remain outside `vsh`'s internal sandbox.

## Runtime Resource Assumptions

- The `Evaluator` bounds call depth (`kMaxCallDepth`), loop iterations (`kMaxLoopIterations`), and cumulative steps (`kMaxEvalSteps`).
- Pipeline output capture enforces a `16 MB` ceiling to prevent unbounded memory growth from external commands.
- Terminal output sanitisation strips control bytes only when writing to an interactive terminal so non-interactive pipes remain lossless.
