# vtop — Multi-Phase Implementation Plan

## Metadata

| Field | Value |
| :--- | :--- |
| Project Name | `vtop` |
| Slug | `vtop` |
| Requirement Prefix | `VTOP` (`TUI` for `userspace/libs/tui/`) |
| Target Profile | `cpp23` |
| Date | `2026-12-31` |
| Capture Status | `LOCKED` |
| Total Regions | `6` |
| Total Parent Requirements | `15` (`11` `VTOP`, `4` `TUI`) |
| Total Leaf Requirements | `39` (`29` `VTOP`, `10` `TUI`) |
| Total Phases | `6` |

## Concept Brief

`vtop` provides a single terminal tool on VictoriOS for visual inspection of live host metrics.
It unifies `CPU`, memory, processes, vendor-neutral `GPU` telemetry, block storage input and output (`I/O`), network traffic, and VictoriOS reliability counters into one terminal dashboard.
The program starts in strict read-only mode by default and switches into guarded interactive mode on explicit user request.
Reusable `VT100` terminal primitives live in `userspace/libs/tui/`, while `vtop` domain logic lives strictly inside `userspace/programs/vtop/`.

### Target Users and Runtime Environment

- **Users:** VictoriOS operators and systems engineers inspecting live host health and resource usage.
- **Runtime:** VictoriOS `x86_64` consoles (`VT100` `GOP` framebuffer `VTY`, `COM1` serial console, and `PTY` sessions under `/bin/sh`). Build as C++23 with zero third-party runtime dependencies.

### Constraints (`SI` Units)

- Complete startup within `100 ms`.
- Default refresh rate is `1 Hz`, configurable from `100 ms` to `10000 ms`.
- Complete one full `/proc` telemetry acquisition pass within `500 ms`.
- Complete metric aggregation, sorting, and history updates within `5 ms` per tick.
- Serialise one `128` by `48` `VT100` frame diff within `10 ms`.
- Keep steady-state `CPU` usage below `2` percent of one core at `1 Hz`.
- Cap resident set size (`RSS`) memory at `16 MB` using fixed-capacity ring buffers and bounded scans.
- Enforce read-only mode by default, require explicit interactive mode and two-step confirmation for process signals, and reject signalling `PID 1` or `vtop` itself.
- Honour `NO_COLOR`, support pure `ASCII` fallback, pair colour alerts with `WARN` and `CRIT` text badges, and provide `--once` plain-text or `JSON` snapshots.

### Explicit Non-Goals

- Exclude Linux, macOS, and Windows host telemetry backends.
- Exclude vendor-specific proprietary `GPU` Software Development Kit (`SDK`) bindings.
- Exclude modifications to VictoriOS kernel or core Ring-3 servers (`vfs`, `blk`, `net`, `drv`); degrade gracefully when optional `/proc` endpoints remain absent.
- Exclude background daemons, persistent time-series databases, and graphical or web user interfaces.
- Exclude root privilege requirements for baseline read-only host metrics.

## Regions of Effort

| Region ID | Title | Target Path | Responsibility Boundary | Parent Range | Leaf Count |
| :--- | :--- | :--- | :--- | :--- | ---: |
| `R1` | Telemetry Acquisition and Parsing | `userspace/programs/vtop/` | Read and parse VictoriOS `/proc` endpoints plus bounded storage, network, and vendor-neutral `GPU` contracts with fault isolation. | `VTOP-001`..`VTOP-003` | `9` |
| `R2` | Metric Aggregation and History Engine | `userspace/programs/vtop/` | Compute monotonic deltas, clamped percentages, I/O and network rates, process sorting and filtering, and fixed-capacity ring buffers. | `VTOP-004`..`VTOP-005` | `5` |
| `R3` | Reusable Terminal User Interface Library (`tui`) | `userspace/libs/tui/` | Provide bounded double-buffered cell canvas, `VT100` diff emitter, layout splitter, reusable widgets, `NO_COLOR`/`ASCII` modes, `termios` session guard, and key decoder. | `TUI-001`..`TUI-003` | `8` |
| `R4` | `vtop` Dashboard Views and Layout | `userspace/programs/vtop/` | Compose multi-panel overview and six zoomed domain views over `userspace/libs/tui/` with compact fallbacks and accessible alerts. | `VTOP-006`..`VTOP-007` | `6` |
| `R5` | CLI, Snapshot Output, and Guarded Interactivity | `userspace/programs/vtop/` | Parse command-line options, write `--once` snapshots, enforce read-only default mode, handle interactive controls, and guard process signalling. | `VTOP-008`..`VTOP-009` | `5` |
| `R6` | Model-First Verification, Testing, and Build | `userspace/libs/tui/` and `userspace/programs/vtop/` | Maintain `SysML` v2 models, formal proofs, host `GTest` suites across all eleven disciplines, `SI` budgets, and acyclic `CMake` builds. | `TUI-004`, `VTOP-010`..`VTOP-011` | `6` |

## Phase Dependency Graph

```mermaid
flowchart LR
    P001["Phase 001: Reusable TUI Library"] --> P004["Phase 004: Dashboard Views and Layout"]
    P002["Phase 002: Telemetry Acquisition and Parsing"] --> P003["Phase 003: Metric Aggregation and History"]
    P003 --> P004
    P003 --> P005["Phase 005: CLI, Snapshots, and Interactivity"]
    P004 --> P005
    P001 --> P006["Phase 006: Runtime Integration and Assurance"]
    P005 --> P006
```

## Phase Index

| Phase | Title | Link | Covered Regions | Assigned Requirements | Depends On |
| :--- | :--- | :--- | :--- | :--- | :--- |
| `001` | Reusable Terminal User Interface Library (`userspace/libs/tui/`) | [Phase 001: Reusable Terminal User Interface Library](./phases/phase-001.MD) | `R3`, `R6` | `TUI-001-01`..`TUI-001-03`, `TUI-002-01`..`TUI-002-03`, `TUI-003-01`..`TUI-003-02`, `TUI-004-01`..`TUI-004-02` | None |
| `002` | VictoriOS Telemetry Acquisition and Parsing | [Phase 002: VictoriOS Telemetry Acquisition and Parsing](./phases/phase-002.MD) | `R1` | `VTOP-001-01`..`VTOP-001-03`, `VTOP-002-01`..`VTOP-002-02`, `VTOP-003-01`..`VTOP-003-04` | None |
| `003` | Metric Aggregation and Bounded History Engine | [Phase 003: Metric Aggregation and Bounded History Engine](./phases/phase-003.MD) | `R2` | `VTOP-004-01`..`VTOP-004-03`, `VTOP-005-01`..`VTOP-005-02` | `002` |
| `004` | `vtop` Dashboard Views and Responsive Layout | [Phase 004: vtop Dashboard Views and Responsive Layout](./phases/phase-004.MD) | `R4` | `VTOP-006-01`..`VTOP-006-03`, `VTOP-007-01`..`VTOP-007-03` | `001`, `003` |
| `005` | CLI, Snapshot Output, and Guarded Interactivity | [Phase 005: CLI, Snapshot Output, and Guarded Interactivity](./phases/phase-005.MD) | `R5` | `VTOP-008-01`..`VTOP-008-02`, `VTOP-009-01`..`VTOP-009-03` | `003`, `004` |
| `006` | Runtime Integration, `SI` Budgets, and Full Assurance | [Phase 006: Runtime Integration, SI Budgets, and Full Assurance](./phases/phase-006.MD) | `R6` | `VTOP-010-01`..`VTOP-010-02`, `VTOP-011-01`..`VTOP-011-02` | `001`, `005` |

## Master Requirements Traceability Registry

| Requirement ID | Parent | Region | Normative `shall` Statement | Target File | Verification | Phase |
| :--- | :--- | :--- | :--- | :--- | :--- | :--- |
| `TUI-001-01` | `TUI-001` | `R3` | The screen canvas shall bound dimensions to `320` by `120` cells and clip every out-of-bounds cell write silently. | `userspace/libs/tui/src/Canvas.cpp` | `unit`, `resilience`, `Z3 SMT`, `ESBMC` | `001` |
| `TUI-001-02` | `TUI-001` | `R3` | The VT100 emitter shall diff consecutive cell buffers and serialise one `128` by `48` frame within `10 ms`. | `userspace/libs/tui/src/Vt100Emitter.cpp` | `unit`, `performance`, `coverage` | `001` |
| `TUI-001-03` | `TUI-001` | `R3` | The style encoder shall suppress `ANSI` colour escapes under `NO_COLOR` mode and substitute pure ASCII glyphs on request. | `userspace/libs/tui/src/StyleEncoder.cpp` | `unit`, `accessibility`, `usability` | `001` |
| `TUI-002-01` | `TUI-002` | `R3` | The layout engine shall split rectangles horizontally or vertically with weighted bounds preserving exact viewport area conservation. | `userspace/libs/tui/src/Layout.cpp` | `unit`, `resilience`, `Z3 SMT` | `001` |
| `TUI-002-02` | `TUI-002` | `R3` | The graph widgets shall draw titled boxes, utilisation bars, and time-series sparklines using Unicode or ASCII glyphs. | `userspace/libs/tui/src/GraphWidgets.cpp` | `unit`, `accessibility`, `coverage` | `001` |
| `TUI-002-03` | `TUI-002` | `R3` | The table widget shall render scrollable selectable rows with aligned columns and bounded ellipsis truncation. | `userspace/libs/tui/src/TableWidget.cpp` | `unit`, `usability`, `ESBMC` | `001` |
| `TUI-003-01` | `TUI-003` | `R3` | The session guard shall enter raw termios mode, track resize signals, and restore terminal state on exit. | `userspace/libs/tui/src/TerminalSession.cpp` | `integration`, `resilience`, `TLA+` | `001` |
| `TUI-003-02` | `TUI-003` | `R3` | The key decoder shall parse printable keys and VT100 navigation sequences within `50 ms` without stalling malformed bytes. | `userspace/libs/tui/src/KeyDecoder.cpp` | `unit`, `fuzz`, `resilience`, `ESBMC` | `001` |
| `TUI-004-01` | `TUI-004` | `R6` | The `TUI` library build shall compile cleanly under strict C++23 warnings with zero third-party runtime dependencies. | `userspace/libs/tui/CMakeLists.txt` | `smoke`, `security`, `coverage` | `001` |
| `TUI-004-02` | `TUI-004` | `R6` | The `TUI` verification suite shall validate canvas bounds, layout conservation, and session restoration across host tests and proofs. | `userspace/libs/tui/tests/TuiTest.cpp` | `unit`, `integration`, `fuzz`, `accessibility`, `Z3 SMT`, `ESBMC`, `TLA+` | `001` |
| `VTOP-001-01` | `VTOP-001` | `R1` | The core parser shall decode CPU, memory, load, and uptime counters from files bounded to `64 kB`. | `userspace/programs/vtop/src/CoreTelemetryParser.cpp` | `unit`, `fuzz`, `coverage`, `ESBMC` | `002` |
| `VTOP-001-02` | `VTOP-001` | `R1` | The process scanner shall enumerate at most `4096` process entries and skip vanished process identifiers without error. | `userspace/programs/vtop/src/ProcessScanner.cpp` | `unit`, `resilience`, `fuzz`, `ESBMC` | `002` |
| `VTOP-001-03` | `VTOP-001` | `R1` | The telemetry reader shall accept a configurable procfs root path and finish full acquisition within `500 ms`. | `userspace/programs/vtop/src/TelemetryReader.cpp` | `integration`, `performance`, `resilience` | `002` |
| `VTOP-002-01` | `VTOP-002` | `R1` | The reliability parser shall decode EDAC error counters, quarantined bad-RAM frame addresses, and redundancy group statistics. | `userspace/programs/vtop/src/ReliabilityParser.cpp` | `unit`, `fuzz`, `coverage`, `ESBMC` | `002` |
| `VTOP-002-02` | `VTOP-002` | `R1` | The platform RAS parser shall decode ECAM, IMC temperature, GPU count, interrupt masks, and failover counters. | `userspace/programs/vtop/src/RasParser.cpp` | `unit`, `fuzz`, `resilience`, `ESBMC` | `002` |
| `VTOP-003-01` | `VTOP-003` | `R1` | The storage parser shall decode at most `64` block devices from diskstats records with I/O times in `ms`. | `userspace/programs/vtop/src/StorageParser.cpp` | `unit`, `fuzz`, `coverage`, `ESBMC` | `002` |
| `VTOP-003-02` | `VTOP-003` | `R1` | The network parser shall decode at most `64` interfaces from network device records including bytes, packets, and errors. | `userspace/programs/vtop/src/NetworkParser.cpp` | `unit`, `fuzz`, `coverage`, `ESBMC` | `002` |
| `VTOP-003-03` | `VTOP-003` | `R1` | The GPU parser shall decode at most `16` vendor-neutral GPU records covering utilisation, memory in `kB`, and power. | `userspace/programs/vtop/src/GpuParser.cpp` | `unit`, `fuzz`, `coverage`, `ESBMC` | `002` |
| `VTOP-003-04` | `VTOP-003` | `R1` | The telemetry reader shall mark missing or malformed optional endpoints unavailable and keep remaining domains active. | `userspace/programs/vtop/src/TelemetryReader.cpp` | `unit`, `resilience`, `security`, `Z3 SMT` | `002` |
| `VTOP-004-01` | `VTOP-004` | `R2` | The compute aggregator shall calculate monotonic CPU, memory, and swap utilisation percentages clamped within `0` to `100`. | `userspace/programs/vtop/src/CpuMemoryMetrics.cpp` | `unit`, `resilience`, `coverage`, `Z3 SMT` | `003` |
| `VTOP-004-02` | `VTOP-004` | `R2` | The device rate calculator shall compute storage throughput, `IOPS`, wait latency in `ms`, and network byte rates safely. | `userspace/programs/vtop/src/DeviceRateMetrics.cpp` | `unit`, `resilience`, `Z3 SMT`, `ESBMC` | `003` |
| `VTOP-004-03` | `VTOP-004` | `R2` | The GPU aggregator shall normalise vendor-neutral utilisation, memory ratios, temperature, and power readings within `5 ms`. | `userspace/programs/vtop/src/GpuMetrics.cpp` | `unit`, `performance`, `Z3 SMT` | `003` |
| `VTOP-005-01` | `VTOP-005` | `R2` | The process model shall sort processes by CPU, memory in `kB`, identifier, or name with case-insensitive filtering. | `userspace/programs/vtop/src/ProcessModel.cpp` | `unit`, `performance`, `resilience`, `ESBMC` | `003` |
| `VTOP-005-02` | `VTOP-005` | `R2` | The history store shall retain `240` samples per series in fixed-capacity ring buffers with zero per-tick allocations. | `userspace/programs/vtop/src/MetricHistory.cpp` | `unit`, `performance`, `Z3 SMT`, `ESBMC` | `003` |
| `VTOP-006-01` | `VTOP-006` | `R4` | The compute panel shall render header status, mode badges, per-core CPU bars, sparklines, and memory utilisation in `MB`. | `userspace/programs/vtop/src/ComputePanel.cpp` | `unit`, `usability`, `coverage` | `004` |
| `VTOP-006-02` | `VTOP-006` | `R4` | The device panels shall render vendor-neutral GPU, storage throughput, and network sparklines with explicit unavailable placeholders when absent. | `userspace/programs/vtop/src/DevicePanels.cpp` | `unit`, `resilience`, `usability` | `004` |
| `VTOP-006-03` | `VTOP-006` | `R4` | The operations panel shall render the sortable process table alongside VictoriOS EDAC, redundancy, and platform RAS summaries. | `userspace/programs/vtop/src/ProcessReliabilityPanel.cpp` | `unit`, `usability`, `coverage` | `004` |
| `VTOP-007-01` | `VTOP-007` | `R4` | The view router shall render the overview plus six zoomed domain views cleanly across `80` by `24` viewports and larger. | `userspace/programs/vtop/src/DashboardView.cpp` | `unit`, `usability`, `integration` | `004` |
| `VTOP-007-02` | `VTOP-007` | `R4` | The layout adapter shall shed secondary graphs or display a resize notice whenever terminal bounds fall below `80` by `24`. | `userspace/programs/vtop/src/DashboardView.cpp` | `unit`, `resilience`, `usability` | `004` |
| `VTOP-007-03` | `VTOP-007` | `R4` | The alert formatter shall pair colour highlights with explicit `WARN` and `CRIT` text markers for accessible fault visibility. | `userspace/programs/vtop/src/AlertFormatter.cpp` | `unit`, `accessibility`, `usability` | `004` |
| `VTOP-008-01` | `VTOP-008` | `R5` | The CLI parser shall validate intervals from `100 ms` to `10000 ms`, views, flags, and `NO_COLOR` with exit code `2` on errors. | `userspace/programs/vtop/src/CliOptions.cpp` | `unit`, `smoke`, `fuzz`, `usability` | `005` |
| `VTOP-008-02` | `VTOP-008` | `R5` | The snapshot writer shall emit deterministic plain-text or JSON host telemetry under `--once` without entering raw terminal mode. | `userspace/programs/vtop/src/SnapshotWriter.cpp` | `unit`, `integration`, `accessibility`, `usability` | `005` |
| `VTOP-009-01` | `VTOP-009` | `R5` | The mode controller shall start read-only by default, accept only quit or mode-switch keys, and block every signal. | `userspace/programs/vtop/src/InteractionController.cpp` | `unit`, `security`, `TLA+` | `005` |
| `VTOP-009-02` | `VTOP-009` | `R5` | The interactive controller shall handle view selection, pause, process scrolling, sorting, filtering, help display, and read-only return. | `userspace/programs/vtop/src/InteractionController.cpp` | `unit`, `integration`, `usability`, `TLA+` | `005` |
| `VTOP-009-03` | `VTOP-009` | `R5` | The signal dispatcher shall require interactive confirmation for termination signals and reject `PID 1` or self. | `userspace/programs/vtop/src/ProcessSignaller.cpp` | `unit`, `security`, `resilience`, `TLA+` | `005` |
| `VTOP-010-01` | `VTOP-010` | `R6` | The application loop shall complete startup within `100 ms` and cap resident memory at `16 MB`. | `userspace/programs/vtop/src/VtopApp.cpp` | `system`, `performance`, `resilience` | `006` |
| `VTOP-010-02` | `VTOP-010` | `R6` | The program entry point shall wire CLI parsing, session guards, and steady-state polling below `2` percent single-core CPU. | `userspace/programs/vtop/src/main.cpp` | `smoke`, `system`, `performance`, `security` | `006` |
| `VTOP-011-01` | `VTOP-011` | `R6` | The vtop build shall link only the `TUI` library with strict C++23 warnings and zero circular module dependencies. | `userspace/programs/vtop/CMakeLists.txt` | `smoke`, `integration`, `security` | `006` |
| `VTOP-011-02` | `VTOP-011` | `R6` | The vtop verification suite shall execute host tests, fuzzing, performance checks, and formal proofs with zero orphan traces. | `userspace/programs/vtop/tests/VtopTest.cpp` | `unit`, `integration`, `system`, `coverage`, `fuzz`, `performance`, `security`, `resilience`, `usability`, `accessibility`, `Z3 SMT`, `ESBMC`, `TLA+` | `006` |

## Vanguard Model-First Handoff

Translate the Master Requirements Traceability Registry into local `SysML` v2 models before authoring C++23 code:

- `userspace/libs/tui/models/sysml/tui_requirements.sysml`
- `userspace/libs/tui/models/sysml/tui_architecture.sysml`
- `userspace/libs/tui/models/sysml/tui_verification.sysml`
- `userspace/programs/vtop/models/sysml/vtop_requirements.sysml`
- `userspace/programs/vtop/models/sysml/vtop_architecture.sysml`
- `userspace/programs/vtop/models/sysml/vtop_verification.sysml`

Run Vanguard checks from the repository root after scaffolding models and builds:

```bash
cmake -B build -G Ninja -DCMAKE_CXX_COMPILER=/usr/bin/clang++ -DCMAKE_C_COMPILER=/usr/bin/clang -DBUILD_TESTING=ON -DVICTORIOS_LIBS_BUILD_TESTS=ON
ctest --test-dir build --no-tests=error --output-on-failure -R '^(webkit_format_check|doxygen_coverage_check|ste100_style_check|module_dag_check|code_standards_check)$'
python3 tools/vanguard/vanguard.py dag .
python3 tools/vanguard/vanguard.py ste100 . build
python3 tools/vanguard/vanguard.py code-standards . build
```

When registering `VTOP` and `TUI` in the repository during implementation, add `VTOP` and `TUI` to `satisfies_id_regex` in `vanguard.toml` and wire `tui` into `userspace/libs/CMakeLists.txt`.
