# Phase 004: `vtop` Dashboard Views and Responsive Layout

[Back to Plan Index](../PLAN.md) | Previous: [Phase 003](./phase-003.MD) | Next: [Phase 005](./phase-005.MD)

## Metadata

| Field | Value |
| :--- | :--- |
| Phase | `004` |
| Title | `vtop` Dashboard Views and Responsive Layout |
| Covered Regions | `R4` |
| Prerequisite Phases | `001`, `003` |
| Assigned Leaf Requirements | `VTOP-006-01`, `VTOP-006-02`, `VTOP-006-03`, `VTOP-007-01`, `VTOP-007-02`, `VTOP-007-03` |
| Status | `COMPLETED` |

## Objective

Compose the visual `vtop` multi-panel dashboard and six zoomed domain views on top of `userspace/libs/tui/`.
Render live `CPU`, memory, vendor-neutral `GPU`, storage `I/O`, network, process, and VictoriOS reliability panels with responsive compact fallbacks and accessible non-colour alert badges.

## Entry Criteria

- Phase `001` (`userspace/libs/tui/`) passes all widget, layout, `NO_COLOR`, and `ASCII` tests.
- Phase `003` metric aggregation structs and ring-buffer views pass all unit and `Z3 SMT` gates.

## Regions and Assigned Requirements

| Requirement ID | Parent | Region | Verbatim `shall` Statement | Target File | Verification |
| :--- | :--- | :--- | :--- | :--- | :--- |
| `VTOP-006-01` | `VTOP-006` | `R4` | The compute panel shall render header status, mode badges, per-core CPU bars, sparklines, and memory utilisation in `MB`. | `userspace/programs/vtop/src/ComputePanel.cpp` | `unit`, `usability`, `coverage` |
| `VTOP-006-02` | `VTOP-006` | `R4` | The device panels shall render vendor-neutral GPU, storage throughput, and network sparklines with explicit unavailable placeholders when absent. | `userspace/programs/vtop/src/DevicePanels.cpp` | `unit`, `resilience`, `usability` |
| `VTOP-006-03` | `VTOP-006` | `R4` | The operations panel shall render the sortable process table alongside VictoriOS EDAC, redundancy, and platform RAS summaries. | `userspace/programs/vtop/src/ProcessReliabilityPanel.cpp` | `unit`, `usability`, `coverage` |
| `VTOP-007-01` | `VTOP-007` | `R4` | The view router shall render the overview plus six zoomed domain views cleanly across `80` by `24` viewports and larger. | `userspace/programs/vtop/src/DashboardView.cpp` | `unit`, `usability`, `integration` |
| `VTOP-007-02` | `VTOP-007` | `R4` | The layout adapter shall shed secondary graphs or display a resize notice whenever terminal bounds fall below `80` by `24`. | `userspace/programs/vtop/src/DashboardView.cpp` | `unit`, `resilience`, `usability` |
| `VTOP-007-03` | `VTOP-007` | `R4` | The alert formatter shall pair colour highlights with explicit `WARN` and `CRIT` text markers for accessible fault visibility. | `userspace/programs/vtop/src/AlertFormatter.cpp` | `unit`, `accessibility`, `usability` |

## Model-First and `SysML` v2 Deliverables

Extend `userspace/programs/vtop/models/sysml/` before authoring dashboard view code:

- `userspace/programs/vtop/models/sysml/vtop_requirements.sysml`: Add `VTOP-006` and `VTOP-007` parent and leaf `requirement def` blocks with `@NormativeRef` tags.
- `userspace/programs/vtop/models/sysml/vtop_architecture.sysml`: Define `ComputePanel`, `DevicePanels`, `ProcessReliabilityPanel`, `DashboardView`, and `AlertFormatter` parts with directed `ModuleDagSpec` edges to `userspace/libs/tui/`.
- `userspace/programs/vtop/models/sysml/vtop_verification.sysml`: Add `@VerificationTrace` links binding `VTOP-006-01`..`VTOP-007-03` to panel sources and host golden-frame tests.

## Implementation Work Packages

Each leaf targets at most one implementation file and at most ten symbols.
Respect Clean Code limits (`<= 800` lines per file, `<= 50` lines per function, `<= 5` parameters, `<= 4` nesting levels, `<= 12` cyclomatic complexity) and `MISRA C++:2023` rules.

| Work Package | Requirement ID | Target File | Planned Symbols (`<= 10`) | Key Implementation Notes |
| :--- | :--- | :--- | :--- | :--- |
| `WP-004-01` | `VTOP-006-01` | `userspace/programs/vtop/src/ComputePanel.cpp` | `renderHeaderBar`, `renderCpuPanel`, `renderMemoryPanel`, `formatMegabytes` | Display uptime, load averages, refresh interval (`ms`), `READ-ONLY` or `INTERACTIVE` badge, per-core bars, and `MB` memory bars. |
| `WP-004-02` | `VTOP-006-02` | `userspace/programs/vtop/src/DevicePanels.cpp` | `renderGpuPanel`, `renderStoragePanel`, `renderNetworkPanel`, `renderUnavailableBox` | Paint `nvtop`, `iostat`, and `bmon` panels with explicit `Unavailable` text whenever an optional `/proc` source is missing. |
| `WP-004-03` | `VTOP-006-03` | `userspace/programs/vtop/src/ProcessReliabilityPanel.cpp` | `renderProcessPanel`, `renderReliabilityPanel`, `formatReliabilityStatus` | Render `TableWidget` for processes (`PID`, state, `CPU%`, `MB`, cmd) plus `EDAC`, quarantine, redundancy, and `RAS` counters. |
| `WP-004-04` | `VTOP-007-01` | `userspace/programs/vtop/src/DashboardView.cpp` | `DashboardViewKind`, `DashboardView::render`, `DashboardView::renderOverview`, `DashboardView::renderZoomed` | Support `overview`, `cpu`, `gpu`, `storage`, `network`, `processes`, and `reliability` layouts using `tui::Layout`. |
| `WP-004-05` | `VTOP-007-02` | `userspace/programs/vtop/src/DashboardView.cpp` | `DashboardView::selectLayoutTier`, `DashboardView::renderCompactNotice` | Shed secondary sparklines on narrow terminals and paint a centred resize notice below `40` by `12`. |
| `WP-004-06` | `VTOP-007-03` | `userspace/programs/vtop/src/AlertFormatter.cpp` | `AlertLevel`, `classifyUtilisation`, `classifyReliability`, `formatAlertBadge` | Return both semantic style and `[WARN]` or `[CRIT]` text prefix so `NO_COLOR` remains unambiguous. |

## Verification and Testing Matrix Plan

| Discipline / Gate | Target / Command | Bound Requirements | Pass Criterion |
| :--- | :--- | :--- | :--- |
| `unit` | `ctest --test-dir build -R '^vtop_tests$' --output-on-failure` | `VTOP-006-01`..`VTOP-007-03` | Golden cell-grid assertions pass for overview and all six zoomed views. |
| `integration` | `DashboardView` + `tui::Canvas` + `tui::Vt100Emitter` pipeline tests | `VTOP-007-01` | Rendered frames produce valid, non-overlapping `VT100` streams across `80` by `24` and `128` by `48`. |
| `coverage` | Host `gcov` summary on dashboard view sources | `VTOP-006-01`, `VTOP-006-03` | Line `>= 90%`, function `>= 95%`, branch `>= 70%`. |
| `resilience` | All optional endpoints absent; viewport sizes `10` by `5`, `40` by `12`, `79` by `23`, `320` by `120` | `VTOP-006-02`, `VTOP-007-02` | Zero crashes, zero overlapping text, clear `Unavailable` and resize messages. |
| `usability` | Mode badge, sort indicator, filter badge, and unit clarity checks | `VTOP-006-01`..`VTOP-007-03` | Every panel displays clear headers, metric `SI` units, and legible status badges. |
| `accessibility` | `NO_COLOR` and pure `ASCII` dashboard rendering checks | `VTOP-007-03` | `[WARN]` and `[CRIT]` markers remain visible with zero colour escape codes. |
| Formal Proof | Waived (`N/A` for pure presentation mapping) | Phase `004` leaves | Bounds and layout conservation inherit formal proofs from Phase `001` (`Z3 SMT` + `ESBMC`) and Phase `003` (`Z3 SMT`). |
| Shared Vanguard Gates | `webkit_format_check`, `doxygen_coverage_check`, `ste100_style_check`, `module_dag_check`, `code_standards_check` | All Phase `004` leaves | All five CTest gates exit with code `0`. |

**Discipline Waivers (Phase 004):**
- `smoke`, `system`, `fuzz`, `performance`, `security`: Covered in Phases `001`, `002`, `005`, and `006`; Phase `004` renders pre-validated metric structs onto the formally bounded `tui::Canvas`.

## Risks and Mitigations

| Risk | Impact | Mitigation |
| :--- | :--- | :--- |
| Overview dashboard looks cramped on standard `80` by `24` serial consoles. | Medium | Use `selectLayoutTier` to prioritise compact bars at `80` by `24` and expand full sparklines at `128` by `48`. |
| Alert severity relies only on red or yellow colours invisible under `NO_COLOR`. | High | Route every alert through `AlertFormatter`, emitting explicit `[WARN]` and `[CRIT]` text tokens alongside styles. |

## Exit Criteria Checklist

- [ ] `SysML` v2 models declare and trace `VTOP-006-01` through `VTOP-007-03` cleanly.
- [ ] Every panel file and top-level symbol carries `@satisfies VTOP-...` annotations.
- [ ] Golden cell-grid tests verify overview, all six zoomed views, unavailable placeholders, small viewports, and `NO_COLOR`/`ASCII` modes.
- [ ] Shared Vanguard gates pass with exit code `0`.
