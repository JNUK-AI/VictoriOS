package VtopRequirements {
    doc /* Normative requirements for the VictoriOS visual host inspection CLI program under userspace/programs/vtop/. */
    private import VictoriosNormativeRef::*;

    requirement def <'VTOP-001'> CoreTelemetryAcquisition {
        doc /* The telemetry subsystem shall collect bounded CPU, memory, load, uptime, and process snapshots from VictoriOS procfs endpoints. */
        @NormativeRef {
            'standard' = "VictoriOS vtop Implementation Plan";
            volume = "Phase 002";
            clause = "VTOP-001";
            normType = "shall";
        }
        requirement <'VTOP-001-01'> coreParser : CoreTelemetryParserReq;
        requirement <'VTOP-001-02'> processScanner : ProcessScannerReq;
        requirement <'VTOP-001-03'> readerBudget : TelemetryReaderBudgetReq;
    }

    requirement def <'VTOP-001-01'> CoreTelemetryParserReq {
        doc /* The core parser shall decode CPU, memory, load, and uptime counters from files bounded to 64 kB. */
        @NormativeRef {
            'standard' = "VictoriOS vtop Implementation Plan";
            volume = "Phase 002";
            clause = "VTOP-001-01";
            normType = "shall";
        }
    }

    requirement def <'VTOP-001-02'> ProcessScannerReq {
        doc /* The process scanner shall enumerate at most 4096 process entries and skip vanished process identifiers without error. */
        @NormativeRef {
            'standard' = "VictoriOS vtop Implementation Plan";
            volume = "Phase 002";
            clause = "VTOP-001-02";
            normType = "shall";
        }
    }

    requirement def <'VTOP-001-03'> TelemetryReaderBudgetReq {
        doc /* The telemetry reader shall accept a configurable procfs root path and finish full acquisition within 500 ms. */
        @NormativeRef {
            'standard' = "VictoriOS vtop Implementation Plan";
            volume = "Phase 002";
            clause = "VTOP-001-03";
            normType = "shall";
        }
    }

    requirement def <'VTOP-002'> ReliabilityTelemetryParsing {
        doc /* The telemetry subsystem shall parse VictoriOS EDAC, quarantine, redundancy, and platform RAS counters into typed snapshots. */
        @NormativeRef {
            'standard' = "VictoriOS vtop Implementation Plan";
            volume = "Phase 002";
            clause = "VTOP-002";
            normType = "shall";
        }
        requirement <'VTOP-002-01'> reliabilityParser : ReliabilityParserReq;
        requirement <'VTOP-002-02'> rasParser : RasParserReq;
    }

    requirement def <'VTOP-002-01'> ReliabilityParserReq {
        doc /* The reliability parser shall decode EDAC error counters, quarantined bad-RAM frame addresses, and redundancy group statistics. */
        @NormativeRef {
            'standard' = "VictoriOS vtop Implementation Plan";
            volume = "Phase 002";
            clause = "VTOP-002-01";
            normType = "shall";
        }
    }

    requirement def <'VTOP-002-02'> RasParserReq {
        doc /* The platform RAS parser shall decode ECAM, IMC temperature, GPU count, interrupt masks, and failover counters. */
        @NormativeRef {
            'standard' = "VictoriOS vtop Implementation Plan";
            volume = "Phase 002";
            clause = "VTOP-002-02";
            normType = "shall";
        }
    }

    requirement def <'VTOP-003'> DeviceAndGpuContracts {
        doc /* The telemetry subsystem shall parse bounded block storage, network, and vendor-neutral GPU contracts with fault isolation. */
        @NormativeRef {
            'standard' = "VictoriOS vtop Implementation Plan";
            volume = "Phase 002";
            clause = "VTOP-003";
            normType = "shall";
        }
        requirement <'VTOP-003-01'> storageParser : StorageParserReq;
        requirement <'VTOP-003-02'> networkParser : NetworkParserReq;
        requirement <'VTOP-003-03'> gpuParser : GpuParserReq;
        requirement <'VTOP-003-04'> domainIsolation : DomainIsolationReq;
    }

    requirement def <'VTOP-003-01'> StorageParserReq {
        doc /* The storage parser shall decode at most 64 block devices from diskstats records with I/O times in ms. */
        @NormativeRef {
            'standard' = "VictoriOS vtop Implementation Plan";
            volume = "Phase 002";
            clause = "VTOP-003-01";
            normType = "shall";
        }
    }

    requirement def <'VTOP-003-02'> NetworkParserReq {
        doc /* The network parser shall decode at most 64 interfaces from network device records including bytes, packets, and errors. */
        @NormativeRef {
            'standard' = "VictoriOS vtop Implementation Plan";
            volume = "Phase 002";
            clause = "VTOP-003-02";
            normType = "shall";
        }
    }

    requirement def <'VTOP-003-03'> GpuParserReq {
        doc /* The GPU parser shall decode at most 16 vendor-neutral GPU records covering utilisation, memory in kB, and power. */
        @NormativeRef {
            'standard' = "VictoriOS vtop Implementation Plan";
            volume = "Phase 002";
            clause = "VTOP-003-03";
            normType = "shall";
        }
    }

    requirement def <'VTOP-003-04'> DomainIsolationReq {
        doc /* The telemetry reader shall mark missing or malformed optional endpoints unavailable and keep remaining domains active. */
        @NormativeRef {
            'standard' = "VictoriOS vtop Implementation Plan";
            volume = "Phase 002";
            clause = "VTOP-003-04";
            normType = "shall";
        }
    }

    requirement def <'VTOP-004'> MonotonicRateAggregation {
        doc /* The metrics engine shall compute monotonic CPU, memory, storage, network, and GPU rates with safe overflow clamping. */
        @NormativeRef {
            'standard' = "VictoriOS vtop Implementation Plan";
            volume = "Phase 003";
            clause = "VTOP-004";
            normType = "shall";
        }
        requirement <'VTOP-004-01'> computeMetrics : ComputeMetricsReq;
        requirement <'VTOP-004-02'> deviceRates : DeviceRateMetricsReq;
        requirement <'VTOP-004-03'> gpuMetrics : GpuMetricsReq;
    }

    requirement def <'VTOP-004-01'> ComputeMetricsReq {
        doc /* The compute aggregator shall calculate monotonic CPU, memory, and swap utilisation percentages clamped within 0 to 100. */
        @NormativeRef {
            'standard' = "VictoriOS vtop Implementation Plan";
            volume = "Phase 003";
            clause = "VTOP-004-01";
            normType = "shall";
        }
    }

    requirement def <'VTOP-004-02'> DeviceRateMetricsReq {
        doc /* The device rate calculator shall compute storage throughput, IOPS, wait latency in ms, and network byte rates safely. */
        @NormativeRef {
            'standard' = "VictoriOS vtop Implementation Plan";
            volume = "Phase 003";
            clause = "VTOP-004-02";
            normType = "shall";
        }
    }

    requirement def <'VTOP-004-03'> GpuMetricsReq {
        doc /* The GPU aggregator shall normalise vendor-neutral utilisation, memory ratios, temperature, and power readings within 5 ms. */
        @NormativeRef {
            'standard' = "VictoriOS vtop Implementation Plan";
            volume = "Phase 003";
            clause = "VTOP-004-03";
            normType = "shall";
        }
    }

    requirement def <'VTOP-005'> ProcessModelAndHistory {
        doc /* The metrics engine shall filter and sort active processes using fixed-capacity time-series ring buffers. */
        @NormativeRef {
            'standard' = "VictoriOS vtop Implementation Plan";
            volume = "Phase 003";
            clause = "VTOP-005";
            normType = "shall";
        }
        requirement <'VTOP-005-01'> processModel : ProcessModelReq;
        requirement <'VTOP-005-02'> metricHistory : MetricHistoryReq;
    }

    requirement def <'VTOP-005-01'> ProcessModelReq {
        doc /* The process model shall sort processes by CPU, memory in kB, identifier, or name with case-insensitive filtering. */
        @NormativeRef {
            'standard' = "VictoriOS vtop Implementation Plan";
            volume = "Phase 003";
            clause = "VTOP-005-01";
            normType = "shall";
        }
    }

    requirement def <'VTOP-005-02'> MetricHistoryReq {
        doc /* The history store shall retain 240 samples per series in fixed-capacity ring buffers with zero per-tick allocations. */
        @NormativeRef {
            'standard' = "VictoriOS vtop Implementation Plan";
            volume = "Phase 003";
            clause = "VTOP-005-02";
            normType = "shall";
        }
    }

    requirement def <'VTOP-006'> DashboardPanels {
        doc /* The dashboard renderer shall present compute, GPU, storage, network, process, and VictoriOS reliability panels using the TUI library. */
        @NormativeRef {
            'standard' = "VictoriOS vtop Implementation Plan";
            volume = "Phase 004";
            clause = "VTOP-006";
            normType = "shall";
        }
        requirement <'VTOP-006-01'> computePanel : ComputePanelReq;
        requirement <'VTOP-006-02'> devicePanels : DevicePanelsReq;
        requirement <'VTOP-006-03'> opsPanel : OperationsPanelReq;
    }

    requirement def <'VTOP-006-01'> ComputePanelReq {
        doc /* The compute panel shall render header status, mode badges, per-core CPU bars, sparklines, and memory utilisation in MB. */
        @NormativeRef {
            'standard' = "VictoriOS vtop Implementation Plan";
            volume = "Phase 004";
            clause = "VTOP-006-01";
            normType = "shall";
        }
    }

    requirement def <'VTOP-006-02'> DevicePanelsReq {
        doc /* The device panels shall render vendor-neutral GPU, storage throughput, and network sparklines with explicit unavailable placeholders when absent. */
        @NormativeRef {
            'standard' = "VictoriOS vtop Implementation Plan";
            volume = "Phase 004";
            clause = "VTOP-006-02";
            normType = "shall";
        }
    }

    requirement def <'VTOP-006-03'> OperationsPanelReq {
        doc /* The operations panel shall render the sortable process table alongside VictoriOS EDAC, redundancy, and platform RAS summaries. */
        @NormativeRef {
            'standard' = "VictoriOS vtop Implementation Plan";
            volume = "Phase 004";
            clause = "VTOP-006-03";
            normType = "shall";
        }
    }

    requirement def <'VTOP-007'> DashboardViewsAndAlerts {
        doc /* The dashboard controller shall support zoomed domain views, compact viewport fallbacks, and accessible non-colour status indicators. */
        @NormativeRef {
            'standard' = "VictoriOS vtop Implementation Plan";
            volume = "Phase 004";
            clause = "VTOP-007";
            normType = "shall";
        }
        requirement <'VTOP-007-01'> viewRouter : ViewRouterReq;
        requirement <'VTOP-007-02'> layoutAdapter : LayoutAdapterReq;
        requirement <'VTOP-007-03'> alertFormatter : AlertFormatterReq;
    }

    requirement def <'VTOP-007-01'> ViewRouterReq {
        doc /* The view router shall render the overview plus six zoomed domain views cleanly across 80 by 24 viewports and larger. */
        @NormativeRef {
            'standard' = "VictoriOS vtop Implementation Plan";
            volume = "Phase 004";
            clause = "VTOP-007-01";
            normType = "shall";
        }
    }

    requirement def <'VTOP-007-02'> LayoutAdapterReq {
        doc /* The layout adapter shall shed secondary graphs or display a resize notice whenever terminal bounds fall below 80 by 24. */
        @NormativeRef {
            'standard' = "VictoriOS vtop Implementation Plan";
            volume = "Phase 004";
            clause = "VTOP-007-02";
            normType = "shall";
        }
    }

    requirement def <'VTOP-007-03'> AlertFormatterReq {
        doc /* The alert formatter shall pair colour highlights with explicit WARN and CRIT text markers for accessible fault visibility. */
        @NormativeRef {
            'standard' = "VictoriOS vtop Implementation Plan";
            volume = "Phase 004";
            clause = "VTOP-007-03";
            normType = "shall";
        }
    }

    requirement def <'VTOP-008'> CliAndSnapshots {
        doc /* The command interface shall validate CLI arguments strictly and emit deterministic plain-text or JSON snapshots without terminal mutation. */
        @NormativeRef {
            'standard' = "VictoriOS vtop Implementation Plan";
            volume = "Phase 005";
            clause = "VTOP-008";
            normType = "shall";
        }
        requirement <'VTOP-008-01'> cliParser : CliParserReq;
        requirement <'VTOP-008-02'> snapshotWriter : SnapshotWriterReq;
    }

    requirement def <'VTOP-008-01'> CliParserReq {
        doc /* The CLI parser shall validate intervals from 100 ms to 10000 ms, views, flags, and NO_COLOR with exit code 2 on errors. */
        @NormativeRef {
            'standard' = "VictoriOS vtop Implementation Plan";
            volume = "Phase 005";
            clause = "VTOP-008-01";
            normType = "shall";
        }
    }

    requirement def <'VTOP-008-02'> SnapshotWriterReq {
        doc /* The snapshot writer shall emit deterministic plain-text or JSON host telemetry under --once without entering raw terminal mode. */
        @NormativeRef {
            'standard' = "VictoriOS vtop Implementation Plan";
            volume = "Phase 005";
            clause = "VTOP-008-02";
            normType = "shall";
        }
    }

    requirement def <'VTOP-009'> GuardedInteractivity {
        doc /* The application controller shall start in read-only mode, switch explicitly to interactive mode, and guard process signalling. */
        @NormativeRef {
            'standard' = "VictoriOS vtop Implementation Plan";
            volume = "Phase 005";
            clause = "VTOP-009";
            normType = "shall";
        }
        requirement <'VTOP-009-01'> readOnlyMode : ReadOnlyModeReq;
        requirement <'VTOP-009-02'> interactiveNav : InteractiveNavigationReq;
        requirement <'VTOP-009-03'> signalGuard : ProcessSignallerReq;
    }

    requirement def <'VTOP-009-01'> ReadOnlyModeReq {
        doc /* The mode controller shall start read-only by default, accept only quit or mode-switch keys, and block every signal. */
        @NormativeRef {
            'standard' = "VictoriOS vtop Implementation Plan";
            volume = "Phase 005";
            clause = "VTOP-009-01";
            normType = "shall";
        }
    }

    requirement def <'VTOP-009-02'> InteractiveNavigationReq {
        doc /* The interactive controller shall handle view selection, pause, process scrolling, sorting, filtering, help display, and read-only return. */
        @NormativeRef {
            'standard' = "VictoriOS vtop Implementation Plan";
            volume = "Phase 005";
            clause = "VTOP-009-02";
            normType = "shall";
        }
    }

    requirement def <'VTOP-009-03'> ProcessSignallerReq {
        doc /* The signal dispatcher shall require interactive confirmation for termination signals and reject PID 1 or self. */
        @NormativeRef {
            'standard' = "VictoriOS vtop Implementation Plan";
            volume = "Phase 005";
            clause = "VTOP-009-03";
            normType = "shall";
        }
    }

    requirement def <'VTOP-010'> RuntimeResourceBudgets {
        doc /* The vtop executable shall integrate telemetry, metrics, dashboard views, and interactive controls within strict SI resource budgets. */
        @NormativeRef {
            'standard' = "VictoriOS vtop Implementation Plan";
            volume = "Phase 006";
            clause = "VTOP-010";
            normType = "shall";
        }
        requirement <'VTOP-010-01'> appLoopBudget : AppLoopBudgetReq;
        requirement <'VTOP-010-02'> mainCpuBudget : MainEntryCpuBudgetReq;
    }

    requirement def <'VTOP-010-01'> AppLoopBudgetReq {
        doc /* The application loop shall complete startup within 100 ms and cap resident memory at 16 MB. */
        @NormativeRef {
            'standard' = "VictoriOS vtop Implementation Plan";
            volume = "Phase 006";
            clause = "VTOP-010-01";
            normType = "shall";
        }
    }

    requirement def <'VTOP-010-02'> MainEntryCpuBudgetReq {
        doc /* The program entry point shall wire CLI parsing, session guards, and steady-state polling below 2 percent single-core CPU. */
        @NormativeRef {
            'standard' = "VictoriOS vtop Implementation Plan";
            volume = "Phase 006";
            clause = "VTOP-010-02";
            normType = "shall";
        }
    }

    requirement def <'VTOP-011'> VtopAssuranceAndBuild {
        doc /* The vtop component shall satisfy acyclic module rules, SysML v2 traceability, and all eleven Vanguard verification disciplines. */
        @NormativeRef {
            'standard' = "VictoriOS vtop Implementation Plan";
            volume = "Phase 006";
            clause = "VTOP-011";
            normType = "shall";
        }
        requirement <'VTOP-011-01'> vtopBuild : VtopBuildReq;
        requirement <'VTOP-011-02'> vtopSuite : VtopVerificationSuiteReq;
    }

    requirement def <'VTOP-011-01'> VtopBuildReq {
        doc /* The vtop build shall link only the TUI library with strict C++23 warnings and zero circular module dependencies. */
        @NormativeRef {
            'standard' = "VictoriOS vtop Implementation Plan";
            volume = "Phase 006";
            clause = "VTOP-011-01";
            normType = "shall";
        }
    }

    requirement def <'VTOP-011-02'> VtopVerificationSuiteReq {
        doc /* The vtop verification suite shall execute host tests, fuzzing, performance checks, and formal proofs with zero orphan traces. */
        @NormativeRef {
            'standard' = "VictoriOS vtop Implementation Plan";
            volume = "Phase 006";
            clause = "VTOP-011-02";
            normType = "shall";
        }
    }
}
