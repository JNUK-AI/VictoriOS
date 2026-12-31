# `vtop` — VictoriOS Visual Host Telemetry Monitor

`vtop` is a single C++23 terminal tool for VictoriOS live host inspection.
It unifies `CPU`, memory, processes, vendor-neutral `GPU` telemetry, storage `I/O`, network traffic, and VictoriOS reliability counters (`/proc/edac`, `/proc/edac_badram`, `/proc/redundancy`, `/proc/ras`).
The tool starts in strict read-only mode by default and switches into guarded interactive mode on request.
It honours `NO_COLOR`, supports pure `ASCII` fallback, and emits deterministic `--once` plain-text or `JSON` snapshots.

## Quick Usage

```sh
vtop                                      # Live read-only dashboard (1 Hz)
vtop --interval 500 --view cpu            # 500 ms refresh focused on CPU & memory
vtop --once --format json                 # Single-shot deterministic JSON snapshot
vtop --interactive --no-colour --ascii    # Interactive mode over monochrome ASCII serial console
```

## Keybindings

- **Read-only mode (default):** Press `i` for interactive mode, or press `q` or `Ctrl-C` to exit. Every other key stays ignored and zero signals dispatch.
- **Interactive navigation:** Press `1`–`7` for views, `p` to pause, arrows/`PgUp`/`PgDn` to scroll, `s`/`R` to sort, `/` to filter, and `?` for help.
- **Interactive control:** Press `k` (`SIGTERM`) or `K` (`SIGKILL`) for two-step `[y/N]` confirmation (refusing `PID <= 1` and self), or press `r` for read-only mode.

## Build and Test

```bash
cmake -S userspace/programs/vtop -B build-vtop -DCMAKE_CXX_COMPILER=/usr/bin/clang++
cmake --build build-vtop
ctest --test-dir build-vtop --output-on-failure
```

## Formal Assurance

- Plan index: [PLAN.md](PLAN.md) and [phases/](phases/).
- Models: `models/sysml/vtop_{requirements,architecture,verification}.sysml` (`VTOP-001`..`VTOP-011`).
- Proofs: `verification/smt/`, `verification/tla/InteractionSafety.tla`.
