# Phase 003: Metric Aggregation and Bounded History Engine

[Back to Plan Index](../PLAN.md) | Previous: [Phase 002](./phase-002.MD) | Next: [Phase 004](./phase-004.MD)

## Metadata

| Field | Value |
| :--- | :--- |
| Phase | `003` |
| Title | Metric Aggregation and Bounded History Engine |
| Covered Regions | `R2` |
| Prerequisite Phases | `002` |
| Assigned Leaf Requirements | `VTOP-004-01`, `VTOP-004-02`, `VTOP-004-03`, `VTOP-005-01`, `VTOP-005-02` |
| Status | `COMPLETED` |

## Objective

Implement the pure, deterministic metric aggregation layer, process sorting and filtering model, and fixed-capacity ring buffers under `userspace/programs/vtop/`.
Guarantee zero division-by-zero faults, strict percentage clamping, zero per-tick dynamic allocation, and sub-`5 ms` update latency.

## Entry Criteria

- Phase `002` telemetry snapshot structures and parsers pass all unit, fuzz, and `ESBMC` gates.
- Snapshot timestamp contract uses `CLOCK_MONOTONIC` nanoseconds.

## Regions and Assigned Requirements

| Requirement ID | Parent | Region | Verbatim `shall` Statement | Target File | Verification |
| :--- | :--- | :--- | :--- | :--- | :--- |
| `VTOP-004-01` | `VTOP-004` | `R2` | The compute aggregator shall calculate monotonic CPU, memory, and swap utilisation percentages clamped within `0` to `100`. | `userspace/programs/vtop/src/CpuMemoryMetrics.cpp` | `unit`, `resilience`, `coverage`, `Z3 SMT` |
| `VTOP-004-02` | `VTOP-004` | `R2` | The device rate calculator shall compute storage throughput, `IOPS`, wait latency in `ms`, and network byte rates safely. | `userspace/programs/vtop/src/DeviceRateMetrics.cpp` | `unit`, `resilience`, `Z3 SMT`, `ESBMC` |
| `VTOP-004-03` | `VTOP-004` | `R2` | The GPU aggregator shall normalise vendor-neutral utilisation, memory ratios, temperature, and power readings within `5 ms`. | `userspace/programs/vtop/src/GpuMetrics.cpp` | `unit`, `performance`, `Z3 SMT` |
| `VTOP-005-01` | `VTOP-005` | `R2` | The process model shall sort processes by CPU, memory in `kB`, identifier, or name with case-insensitive filtering. | `userspace/programs/vtop/src/ProcessModel.cpp` | `unit`, `performance`, `resilience`, `ESBMC` |
| `VTOP-005-02` | `VTOP-005` | `R2` | The history store shall retain `240` samples per series in fixed-capacity ring buffers with zero per-tick allocations. | `userspace/programs/vtop/src/MetricHistory.cpp` | `unit`, `performance`, `Z3 SMT`, `ESBMC` |

## Model-First and `SysML` v2 Deliverables

Extend `userspace/programs/vtop/models/sysml/` before writing metric engine code:

- `userspace/programs/vtop/models/sysml/vtop_requirements.sysml`: Add `VTOP-004` and `VTOP-005` parent and leaf `requirement def` blocks with `@NormativeRef` tags.
- `userspace/programs/vtop/models/sysml/vtop_architecture.sysml`: Define `CpuMemoryMetrics`, `DeviceRateMetrics`, `GpuMetrics`, `ProcessModel`, and `MetricHistory` parts and acyclic edges from Phase `002` snapshot types.
- `userspace/programs/vtop/models/sysml/vtop_verification.sysml`: Link `VTOP-004-01`..`VTOP-005-02` to implementation files, `Z3 SMT` proofs, `ESBMC` harnesses, and tests.

## Implementation Work Packages

Each leaf targets at most one implementation file and at most ten symbols.
Respect Clean Code limits (`<= 800` lines per file, `<= 50` lines per function, `<= 5` parameters, `<= 4` nesting levels, `<= 12` cyclomatic complexity) and `MISRA C++:2023` rules.

| Work Package | Requirement ID | Target File | Planned Symbols (`<= 10`) | Key Implementation Notes |
| :--- | :--- | :--- | :--- | :--- |
| `WP-003-01` | `VTOP-004-01` | `userspace/programs/vtop/src/CpuMemoryMetrics.cpp` | `computeCpuDelta`, `computeMemMetrics`, `clampPercent`, `ComputeSummary` | Clamp regressed counters to `0` and guard zero denominators; output `[0.0, 100.0]`. |
| `WP-003-02` | `VTOP-004-02` | `userspace/programs/vtop/src/DeviceRateMetrics.cpp` | `computeDiskRates`, `computeNetRates`, `safeDelta`, `safeRatePerSecond` | Match devices by stable name across ticks; return `0` rate whenever elapsed `dt == 0 ms`. |
| `WP-003-03` | `VTOP-004-03` | `userspace/programs/vtop/src/GpuMetrics.cpp` | `aggregateGpuMetrics`, `GpuSummary`, `computeMemoryRatio` | Normalise utilisation, memory ratio, temperature, and milliwatt power with zero vendor branches. |
| `WP-003-04` | `VTOP-005-01` | `userspace/programs/vtop/src/ProcessModel.cpp` | `ProcessSortKey`, `ProcessQuery`, `ProcessModel::update`, `ProcessModel::filterAndSort`, `matchesFilter` | Compute per-process `CPU` delta; support ascending/descending sort and ASCII case-insensitive substring matching. |
| `WP-003-05` | `VTOP-005-02` | `userspace/programs/vtop/src/MetricHistory.cpp` | `RingSeries`, `MetricHistory`, `MetricHistory::pushSample`, `MetricHistory::seriesView`, `MetricHistory::reset` | Pre-allocate `240`-entry fixed arrays (`std::array`); zero heap allocation during `pushSample`. |

## Verification and Testing Matrix Plan

| Discipline / Gate | Target / Command | Bound Requirements | Pass Criterion |
| :--- | :--- | :--- | :--- |
| `unit` | `ctest --test-dir build -R '^vtop_tests$' --output-on-failure` | `VTOP-004-01`..`VTOP-005-02` | Exact rate, clamping, sort-order, filter, and ring-wrap assertions pass. |
| `coverage` | Host `gcov` summary on metric engine sources | `VTOP-004-01` | Line `>= 90%`, function `>= 95%`, branch `>= 70%`. |
| `performance` | `256`-process aggregation, sort, and history benchmark in `vtop_tests` | `VTOP-004-03`, `VTOP-005-01`, `VTOP-005-02` | Full tick aggregation finishes within `<= 5 ms` with zero heap allocations per tick. |
| `resilience` | Counter wrap-around, `dt == 0 ms`, hot-unplugged devices, vanished PIDs | `VTOP-004-01`, `VTOP-004-02`, `VTOP-005-01` | Zero NaN, zero Inf, zero division-by-zero traps, clean stale-entry eviction. |
| Formal Proof (`Z3 SMT`) | `userspace/programs/vtop/verification/smt/metrics_invariants_proof.py` | `VTOP-004-01`, `VTOP-004-02`, `VTOP-004-03`, `VTOP-005-02` | Proves `[0, 100]` clamping, zero-divisor safety, and ring-buffer index bounds; mutant check `sat`. |
| Formal Proof (`ESBMC`) | `userspace/programs/vtop/verification/bmc/metrics_bounds_bmc.cpp` | `VTOP-004-02`, `VTOP-005-01`, `VTOP-005-02` | Bounded loops and array access safety verified; vacuity probe fails. |
| Shared Vanguard Gates | `webkit_format_check`, `doxygen_coverage_check`, `ste100_style_check`, `module_dag_check`, `code_standards_check` | All Phase `003` leaves | All five CTest gates exit with code `0`. |

**Discipline Waivers (Phase 003):**
- `smoke`, `integration`, `system`, `fuzz`, `security`, `usability`, `accessibility`: Phases `002`, `004`, `005`, and `006` cover these disciplines. Phase `003` performs pure numeric transforms over validated Phase `002` structures.

## Risks and Mitigations

| Risk | Impact | Mitigation |
| :--- | :--- | :--- |
| Interface or disk counter resets after hot-reload produce negative unsigned wrap-around spikes. | High | Guard every delta with `current >= previous ? current - previous : 0` and verify in `Z3 SMT`. |
| Sorting `4096` processes on every tick exceeds the `5 ms` budget on QEMU `TCG`. | Medium | Operate over compact index handles, pre-allocate scratch arrays, and benchmark `256` and `4096` process ticks. |
| Ring-buffer indexing drifts by one after `240` samples. | Medium | Prove `(head + count) % 240` and oldest-to-newest ordering invariants in `Z3 SMT` and `ESBMC`. |

## Exit Criteria Checklist

- [ ] `SysML` v2 models trace `VTOP-004-01` through `VTOP-005-02` cleanly.
- [ ] Every metric engine file and top-level symbol carries `@satisfies VTOP-...` annotations.
- [ ] Unit, resilience, and `<= 5 ms` performance tests pass with zero per-tick allocations.
- [ ] `Z3 SMT` and `ESBMC` proofs pass with mutant and vacuity checks.
- [ ] Shared Vanguard gates pass with exit code `0`.
