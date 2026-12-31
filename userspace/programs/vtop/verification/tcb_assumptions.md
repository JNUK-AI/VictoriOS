# Trusted Computing Base Assumptions for `userspace/programs/vtop/`

`vtop` relies strictly on `ISO/IEC 14882:2024` C++23, base `POSIX.1-2024` syscalls, `userspace/libs/tui/`, and VictoriOS `/proc` text endpoints.

## Audited Boundary Interfaces

- `userspace/programs/vtop/src/TelemetryReader.cpp`: Relies on `open`, `read`, `close`, `opendir`, `readdir`, `closedir`, and `clock_gettime(CLOCK_MONOTONIC)` adhering to `POSIX.1-2024`.
- `userspace/programs/vtop/src/ProcessSignaller.cpp`: Relies on `kill` and `getpid` enforcing `POSIX.1-2024` permission checks (`EPERM`, `ESRCH`).
- `userspace/programs/vtop/src/VtopApp.cpp`: Relies on `poll` waking on terminal input readiness or tick timeout expiry in milliseconds.

## Explicit Non-Assumptions

- `vtop` does not assume `/proc/diskstats`, `/proc/net/dev`, or `/proc/gpu` exist on every VictoriOS boot; missing or malformed optional files isolate cleanly as `Unavailable` or `ParseError`.
- `vtop` does not trust raw `/proc` strings; every file read caps at `64 kB`, integer parsing checks overflow, and control bytes are sanitised before display.
