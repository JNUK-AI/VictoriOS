# Architecture — `userspace/programs/vtop/`

`vtop` follows a strict acyclic four-stage pipeline linking only `userspace/libs/tui/`:

1. **Telemetry Acquisition (`TelemetryReader`, `*Parser`):** Read bounded (`<= 64 kB`) VictoriOS `/proc` files within `500 ms`. Isolate optional `/proc/diskstats`, `/proc/net/dev`, and `/proc/gpu` failures cleanly.
2. **Metrics and History Engine (`CpuMemoryMetrics`, `DeviceRateMetrics`, `GpuMetrics`, `ProcessModel`, `MetricHistory`):** Compute safe deltas and clamped percentages within `5 ms`. Store `240` fixed-capacity samples per series with zero per-tick allocations.
3. **Visual Dashboard (`DashboardView`, `ComputePanel`, `DevicePanels`, `ProcessReliabilityPanel`, `AlertFormatter`):** Paint overview and six zoomed views onto `tui::Canvas`. Pair colour alerts with explicit `[WARN]` and `[CRIT]` markers.
4. **CLI, Snapshots, and Guarded Control (`CliOptions`, `SnapshotWriter`, `InteractionController`, `ProcessSignaller`, `VtopApp`):** Validate options and default to read-only mode. Meet `<= 100 ms` startup, `< 2%` `CPU`, and `<= 16 MB` `RSS`.
