# Phase 002: VictoriOS Telemetry Acquisition and Parsing

[Back to Plan Index](../PLAN.md) | Previous: [Phase 001](./phase-001.MD) | Next: [Phase 003](./phase-003.MD)

## Metadata

| Field | Value |
| :--- | :--- |
| Phase | `002` |
| Title | VictoriOS Telemetry Acquisition and Parsing |
| Covered Regions | `R1` |
| Prerequisite Phases | `None` |
| Assigned Leaf Requirements | `VTOP-001-01`, `VTOP-001-02`, `VTOP-001-03`, `VTOP-002-01`, `VTOP-002-02`, `VTOP-003-01`, `VTOP-003-02`, `VTOP-003-03`, `VTOP-003-04` |
| Status | `COMPLETED` |

## Objective

Implement the bounded VictoriOS `/proc` acquisition layer and pure text parsers under `userspace/programs/vtop/`.
Acquire core `CPU`, memory, load, uptime, process, reliability (`EDAC`, redundancy, `RAS`), storage, network, and vendor-neutral `GPU` telemetry within `500 ms` with strict fault isolation.

## Entry Criteria

- Master requirements registry in [PLAN.md](../PLAN.md) carries `LOCKED` status.
- VictoriOS `/proc` text formats in [ProcFs.hpp](../../../include/victorios/sys/ProcFs.hpp) confirm exact field keys for core and reliability files.

## Regions and Assigned Requirements

| Requirement ID | Parent | Region | Verbatim `shall` Statement | Target File | Verification |
| :--- | :--- | :--- | :--- | :--- | :--- |
| `VTOP-001-01` | `VTOP-001` | `R1` | The core parser shall decode CPU, memory, load, and uptime counters from files bounded to `64 kB`. | `userspace/programs/vtop/src/CoreTelemetryParser.cpp` | `unit`, `fuzz`, `coverage`, `ESBMC` |
| `VTOP-001-02` | `VTOP-001` | `R1` | The process scanner shall enumerate at most `4096` process entries and skip vanished process identifiers without error. | `userspace/programs/vtop/src/ProcessScanner.cpp` | `unit`, `resilience`, `fuzz`, `ESBMC` |
| `VTOP-001-03` | `VTOP-001` | `R1` | The telemetry reader shall accept a configurable procfs root path and finish full acquisition within `500 ms`. | `userspace/programs/vtop/src/TelemetryReader.cpp` | `integration`, `performance`, `resilience` |
| `VTOP-002-01` | `VTOP-002` | `R1` | The reliability parser shall decode EDAC error counters, quarantined bad-RAM frame addresses, and redundancy group statistics. | `userspace/programs/vtop/src/ReliabilityParser.cpp` | `unit`, `fuzz`, `coverage`, `ESBMC` |
| `VTOP-002-02` | `VTOP-002` | `R1` | The platform RAS parser shall decode ECAM, IMC temperature, GPU count, interrupt masks, and failover counters. | `userspace/programs/vtop/src/RasParser.cpp` | `unit`, `fuzz`, `resilience`, `ESBMC` |
| `VTOP-003-01` | `VTOP-003` | `R1` | The storage parser shall decode at most `64` block devices from diskstats records with I/O times in `ms`. | `userspace/programs/vtop/src/StorageParser.cpp` | `unit`, `fuzz`, `coverage`, `ESBMC` |
| `VTOP-003-02` | `VTOP-003` | `R1` | The network parser shall decode at most `64` interfaces from network device records including bytes, packets, and errors. | `userspace/programs/vtop/src/NetworkParser.cpp` | `unit`, `fuzz`, `coverage`, `ESBMC` |
| `VTOP-003-03` | `VTOP-003` | `R1` | The GPU parser shall decode at most `16` vendor-neutral GPU records covering utilisation, memory in `kB`, and power. | `userspace/programs/vtop/src/GpuParser.cpp` | `unit`, `fuzz`, `coverage`, `ESBMC` |
| `VTOP-003-04` | `VTOP-003` | `R1` | The telemetry reader shall mark missing or malformed optional endpoints unavailable and keep remaining domains active. | `userspace/programs/vtop/src/TelemetryReader.cpp` | `unit`, `resilience`, `security`, `Z3 SMT` |

## Model-First and `SysML` v2 Deliverables

Create initial `SysML` v2 models in `userspace/programs/vtop/models/sysml/` before implementing parsers:

- `userspace/programs/vtop/models/sysml/vtop_requirements.sysml`: Add `VTOP-001` through `VTOP-003` parent and leaf `requirement def` blocks with `doc /* ... */` text and `@NormativeRef` tags.
- `userspace/programs/vtop/models/sysml/vtop_architecture.sysml`: Declare telemetry parser parts, snapshot data ports, and `ModuleDagSpec` edges keeping parsers independent of `userspace/libs/tui/`.
- `userspace/programs/vtop/models/sysml/vtop_verification.sysml`: Add `@VerificationTrace` entries linking `VTOP-001-01`..`VTOP-003-04` to parser sources, `ESBMC`/`Z3` proofs, and host test suites.
- `userspace/programs/vtop/verification/tcb_assumptions.md`: Document `/proc` filesystem contract assumptions and `POSIX` file descriptor boundary assumptions.

## Implementation Work Packages

Each leaf targets at most one implementation file and at most ten symbols.
Respect Clean Code limits (`<= 800` lines per file, `<= 50` lines per function, `<= 5` parameters, `<= 4` nesting levels, `<= 12` cyclomatic complexity) and `MISRA C++:2023` namespace alignment (`userspace::programs::vtop`).

| Work Package | Requirement ID | Target File | Planned Symbols (`<= 10`) | Key Implementation Notes |
| :--- | :--- | :--- | :--- | :--- |
| `WP-002-01` | `VTOP-001-01` | `userspace/programs/vtop/src/CoreTelemetryParser.cpp` | `parseProcStat`, `parseProcMemInfo`, `parseProcLoadAvg`, `parseProcUptime`, `parseBoundedUint64` | Bound reads to `64 kB` and CPU cores to `64`; reject integer overflow safely. |
| `WP-002-02` | `VTOP-001-02` | `userspace/programs/vtop/src/ProcessScanner.cpp` | `ProcessScanner`, `ProcessScanner::scan`, `parsePidStat`, `parsePidStatus`, `sanitiseCmdline` | Cap scan at `4096` processes; ignore `ENOENT` on exited PIDs; strip control characters from `cmdline`. |
| `WP-002-03` | `VTOP-001-03` | `userspace/programs/vtop/src/TelemetryReader.cpp` | `TelemetryReader`, `TelemetryReader::captureSnapshot`, `TelemetryReader::readBoundedFile` | Inject `/proc` root path; stamp snapshots via `CLOCK_MONOTONIC`; meet `<= 500 ms` budget. |
| `WP-002-04` | `VTOP-002-01` | `userspace/programs/vtop/src/ReliabilityParser.cpp` | `parseProcEdac`, `parseProcEdacBadRam`, `parseProcRedundancy`, `parseHex64` | Match exact VictoriOS `ProcFs::formatEdacInfo`, `formatEdacBadRam`, and `formatRedundancyInfo` keys. |
| `WP-002-05` | `VTOP-002-02` | `userspace/programs/vtop/src/RasParser.cpp` | `parseProcRas`, `RasSnapshot`, `extractRasField` | Decode all `15` `/proc/ras` fields including `ImcMaxTempC`, `GpuCount`, masks, and failovers. |
| `WP-002-06` | `VTOP-003-01` | `userspace/programs/vtop/src/StorageParser.cpp` | `parseProcDiskStats`, `DiskRawSample`, `parseDiskLine` | Cap at `64` devices; decode reads, writes, sectors, I/O time in `ms`, weighted time, and in-flight count. |
| `WP-002-07` | `VTOP-003-02` | `userspace/programs/vtop/src/NetworkParser.cpp` | `parseProcNetDev`, `NetRawSample`, `parseNetInterfaceLine` | Cap at `64` interfaces; decode Rx/Tx bytes, packets, errors, and drops. |
| `WP-002-08` | `VTOP-003-03` | `userspace/programs/vtop/src/GpuParser.cpp` | `parseProcGpu`, `GpuRawSample`, `parseGpuRecord` | Cap at `16` GPUs; vendor-neutral key-value contract (`id`, `name`, `util_pct`, `mem_used_kb`, `mem_total_kb`, `temp_c`, `power_mw`, `clock_mhz`). |
| `WP-002-09` | `VTOP-003-04` | `userspace/programs/vtop/src/TelemetryReader.cpp` | `DomainStatus`, `TelemetryReader::captureOptionalDomain`, `TelemetryReader::closeDescriptor` | Classify `Available`, `Unavailable`, or `ParseError` per domain; guarantee zero descriptor leaks. |

## Verification and Testing Matrix Plan

| Discipline / Gate | Target / Command | Bound Requirements | Pass Criterion |
| :--- | :--- | :--- | :--- |
| `unit` | `ctest --test-dir build -R '^vtop_tests$' --output-on-failure` | `VTOP-001-01`..`VTOP-003-04` | Non-zero executed parser tests, zero failures. |
| `integration` | Fixture `/proc` tree acquisition test in `vtop_tests` | `VTOP-001-03`, `VTOP-003-04` | End-to-end multi-domain snapshot populates accurately from synthetic `/proc`. |
| `coverage` | Host `gcov` summary on telemetry parser sources | `VTOP-001-01`, `VTOP-002-01`, `VTOP-003-01`..`VTOP-003-03` | Line `>= 90%`, function `>= 95%`, branch `>= 70%`. |
| `fuzz` | Mutated, truncated, and overflow-string corpus across every parser | `VTOP-001-01`..`VTOP-001-02`, `VTOP-002-01`..`VTOP-002-02`, `VTOP-003-01`..`VTOP-003-03` | Zero crashes, zero UB, zero buffer overruns. |
| `performance` | `256`-process synthetic `/proc` acquisition benchmark | `VTOP-001-03` | Full acquisition pass finishes within `<= 500 ms`. |
| `security` | Oversized file truncation (`> 64 kB`), control-byte sanitisation, descriptor hygiene | `VTOP-003-04`, `VTOP-001-02` | Bounded reads and zero leaked descriptors. |
| `resilience` | Missing optional files, partial writes, vanished `<pid>` entries | `VTOP-001-02`, `VTOP-001-03`, `VTOP-002-02`, `VTOP-003-04` | Unavailable domain isolated while active domains continue updating. |
| Formal Proof (`ESBMC`) | `userspace/programs/vtop/verification/bmc/telemetry_parsers_bmc.cpp` | `VTOP-001-01`, `VTOP-001-02`, `VTOP-002-01`, `VTOP-002-02`, `VTOP-003-01`..`VTOP-003-03` | Bounded loops and integer overflow guards verified; vacuity probe fails. |
| Formal Proof (`Z3 SMT`) | `userspace/programs/vtop/verification/smt/domain_isolation_proof.py` | `VTOP-003-04` | Proves single-domain failure never invalidates unrelated domain status; mutant check `sat`. |
| Shared Vanguard Gates | `webkit_format_check`, `doxygen_coverage_check`, `ste100_style_check`, `module_dag_check`, `code_standards_check` | All Phase `002` leaves | All five CTest gates exit with code `0`. |

**Discipline Waivers (Phase 002):**
- `smoke`, `system`, `usability`, `accessibility`: Deferred to Phases `004`–`006` because Phase `002` builds internal `/proc` parsers with no `CLI` or terminal output yet.

## Risks and Mitigations

| Risk | Impact | Mitigation |
| :--- | :--- | :--- |
| VictoriOS `/proc/diskstats`, `/proc/net/dev`, or `/proc/gpu` remains absent on current OS builds. | Medium | Isolate optional domains behind explicit `DomainStatus::Unavailable` states and verify with synthetic fixture tests. |
| Malicious or corrupted `/proc/<pid>/cmdline` injects raw terminal escape sequences. | High | Sanitise all parsed text fields in `ProcessScanner` by replacing control bytes below `0x20` and `0x7F`. |
| Numeric overflow on `64`-bit kernel tick or byte counters causes undefined behaviour. | Medium | Implement checked base-10 and base-16 integer decoders verified with `ESBMC` and fuzz tests. |

## Exit Criteria Checklist

- [ ] `SysML` v2 models declare and trace `VTOP-001-01` through `VTOP-003-04` with `@NormativeRef` and `@VerificationTrace`.
- [ ] Every parser file and top-level symbol carries `@satisfies VTOP-...` tags and adheres to Clean Code limits.
- [ ] Host `GTest` unit, integration, fuzz, performance (`<= 500 ms`), and resilience tests pass.
- [ ] `ESBMC` and `Z3 SMT` proofs pass including vacuity and mutant checks.
- [ ] Shared Vanguard gates pass with exit code `0`.
