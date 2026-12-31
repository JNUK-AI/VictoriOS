# Trusted Computing Base Assumptions for `userspace/libs/tui/`

The reusable terminal user interface library depends only on the `ISO/IEC 14882:2024` C++23 standard library and base `POSIX.1-2024` terminal interfaces.

## Audited Boundary Interfaces

- `userspace/libs/tui/src/TerminalSession.cpp`: Relies on `tcgetattr`, `tcsetattr`, `ioctl` (`TIOCGWINSZ`), `isatty`, and `sigaction` (`SIGWINCH`, `SIGINT`, `SIGTERM`) behaving per `POSIX.1-2024`.
- `userspace/libs/tui/src/Vt100Emitter.cpp`: Assumes the receiving VictoriOS `VTY`, serial console, or `PTY` interprets standard `VT100` cursor addressing (`CSI row;col H`), clear-screen (`CSI 2 J`), and `16`-colour `ANSI` `SGR` sequences.

## Explicit Non-Assumptions

- The library does not assume `TIOCGWINSZ` always returns non-zero dimensions; it falls back cleanly to `80` columns by `24` rows.
- The library does not assume well-formed input byte streams; `userspace/libs/tui/src/KeyDecoder.cpp` bounds escape buffers and expires incomplete sequences after `50 ms`.
