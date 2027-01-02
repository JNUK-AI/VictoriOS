package VtopVerification {
    doc /* Verification trace matrix binding every VTOP parent and leaf requirement to sources, proofs, and tests. */
    private import VictoriosNormativeRef::*;
    private import VtopRequirements::*;

    verification def VerifyVtop001 {
        doc /* Parent trace for VTOP-001 core procfs acquisition and process scanning. */
        @VerificationTrace {
            requirementId = "VTOP-001";
            subsystem = "vtop";
            status = "verified";
            targetPhase = "Phase 3";
            component = "userspace/programs/vtop/include/vtop/TelemetryTypes.hpp, userspace/programs/vtop/include/vtop/TelemetryParsers.hpp, userspace/programs/vtop/include/vtop/TelemetryReader.hpp, userspace/programs/vtop/src/CoreTelemetryParser.cpp, userspace/programs/vtop/src/ProcessScanner.cpp, userspace/programs/vtop/src/TelemetryReader.cpp";
            smtProof = "userspace/programs/vtop/verification/smt/telemetry_bounds_proof.py";
            bmcProof = "";
            tlaModel = "";
            runtimeTest = "userspace/programs/vtop/tests/VtopTest.cpp";
        }
        objective { verify requirement req : CoreTelemetryAcquisition; }
    }

    verification def VerifyCoreParser {
        doc /* Verify bounded core procfs parser for stat, meminfo, loadavg, and uptime. */
        @VerificationTrace {
            requirementId = "VTOP-001-01";
            parentRequirementId = "VTOP-001";
            subsystem = "vtop";
            status = "verified";
            targetPhase = "Phase 3";
            component = "userspace/programs/vtop/src/CoreTelemetryParser.cpp";
            smtProof = "userspace/programs/vtop/verification/smt/telemetry_bounds_proof.py";
            bmcProof = "";
            tlaModel = "";
            runtimeTest = "userspace/programs/vtop/tests/VtopTest.cpp";
        }
        objective { verify requirement req : CoreTelemetryParserReq; }
    }

    verification def VerifyProcessScanner {
        doc /* Verify bounded 4096-process scanner with vanished PID tolerance. */
        @VerificationTrace {
            requirementId = "VTOP-001-02";
            parentRequirementId = "VTOP-001";
            subsystem = "vtop";
            status = "verified";
            targetPhase = "Phase 3";
            component = "userspace/programs/vtop/src/ProcessScanner.cpp";
            smtProof = "userspace/programs/vtop/verification/smt/telemetry_bounds_proof.py";
            bmcProof = "";
            tlaModel = "";
            runtimeTest = "userspace/programs/vtop/tests/VtopTest.cpp";
        }
        objective { verify requirement req : ProcessScannerReq; }
    }

    verification def VerifyTelemetryReaderBudget {
        doc /* Verify injectable procfs root path and 500 ms acquisition budget. */
        @VerificationTrace {
            requirementId = "VTOP-001-03";
            parentRequirementId = "VTOP-001";
            subsystem = "vtop";
            status = "runtime";
            targetPhase = "Phase 3";
            component = "userspace/programs/vtop/src/TelemetryReader.cpp";
            smtProof = "";
            bmcProof = "";
            tlaModel = "";
            runtimeTest = "userspace/programs/vtop/tests/VtopTest.cpp";
        }
        objective { verify requirement req : TelemetryReaderBudgetReq; }
    }

    verification def VerifyVtop002 {
        doc /* Parent trace for VTOP-002 VictoriOS EDAC, redundancy, and RAS parsers. */
        @VerificationTrace {
            requirementId = "VTOP-002";
            subsystem = "vtop";
            status = "verified";
            targetPhase = "Phase 3";
            component = "userspace/programs/vtop/include/vtop/TelemetryTypes.hpp, userspace/programs/vtop/src/ReliabilityParser.cpp, userspace/programs/vtop/src/RasParser.cpp";
            smtProof = "userspace/programs/vtop/verification/smt/telemetry_bounds_proof.py";
            bmcProof = "";
            tlaModel = "";
            runtimeTest = "userspace/programs/vtop/tests/VtopTest.cpp";
        }
        objective { verify requirement req : ReliabilityTelemetryParsing; }
    }

    verification def VerifyReliabilityParser {
        doc /* Verify EDAC, bad-RAM quarantine, and redundancy procfs parsing. */
        @VerificationTrace {
            requirementId = "VTOP-002-01";
            parentRequirementId = "VTOP-002";
            subsystem = "vtop";
            status = "verified";
            targetPhase = "Phase 3";
            component = "userspace/programs/vtop/src/ReliabilityParser.cpp";
            smtProof = "userspace/programs/vtop/verification/smt/telemetry_bounds_proof.py";
            bmcProof = "";
            tlaModel = "";
            runtimeTest = "userspace/programs/vtop/tests/VtopTest.cpp";
        }
        objective { verify requirement req : ReliabilityParserReq; }
    }

    verification def VerifyRasParser {
        doc /* Verify platform RAS snapshot parsing from /proc/ras. */
        @VerificationTrace {
            requirementId = "VTOP-002-02";
            parentRequirementId = "VTOP-002";
            subsystem = "vtop";
            status = "verified";
            targetPhase = "Phase 3";
            component = "userspace/programs/vtop/src/RasParser.cpp";
            smtProof = "userspace/programs/vtop/verification/smt/telemetry_bounds_proof.py";
            bmcProof = "";
            tlaModel = "";
            runtimeTest = "userspace/programs/vtop/tests/VtopTest.cpp";
        }
        objective { verify requirement req : RasParserReq; }
    }

    verification def VerifyVtop003 {
        doc /* Parent trace for VTOP-003 storage, network, GPU parsers, and domain isolation. */
        @VerificationTrace {
            requirementId = "VTOP-003";
            subsystem = "vtop";
            status = "verified";
            targetPhase = "Phase 3";
            component = "userspace/programs/vtop/include/vtop/TelemetryTypes.hpp, userspace/programs/vtop/include/vtop/TelemetryReader.hpp, userspace/programs/vtop/src/StorageParser.cpp, userspace/programs/vtop/src/NetworkParser.cpp, userspace/programs/vtop/src/GpuParser.cpp, userspace/programs/vtop/src/TelemetryReader.cpp";
            smtProof = "userspace/programs/vtop/verification/smt/domain_isolation_proof.py";
            bmcProof = "";
            tlaModel = "";
            runtimeTest = "userspace/programs/vtop/tests/VtopTest.cpp";
        }
        objective { verify requirement req : DeviceAndGpuContracts; }
    }

    verification def VerifyStorageParser {
        doc /* Verify bounded 64-device diskstats parser. */
        @VerificationTrace {
            requirementId = "VTOP-003-01";
            parentRequirementId = "VTOP-003";
            subsystem = "vtop";
            status = "verified";
            targetPhase = "Phase 3";
            component = "userspace/programs/vtop/src/StorageParser.cpp";
            smtProof = "userspace/programs/vtop/verification/smt/telemetry_bounds_proof.py";
            bmcProof = "";
            tlaModel = "";
            runtimeTest = "userspace/programs/vtop/tests/VtopTest.cpp";
        }
        objective { verify requirement req : StorageParserReq; }
    }

    verification def VerifyNetworkParser {
        doc /* Verify bounded 64-interface network device parser. */
        @VerificationTrace {
            requirementId = "VTOP-003-02";
            parentRequirementId = "VTOP-003";
            subsystem = "vtop";
            status = "verified";
            targetPhase = "Phase 3";
            component = "userspace/programs/vtop/src/NetworkParser.cpp";
            smtProof = "userspace/programs/vtop/verification/smt/telemetry_bounds_proof.py";
            bmcProof = "";
            tlaModel = "";
            runtimeTest = "userspace/programs/vtop/tests/VtopTest.cpp";
        }
        objective { verify requirement req : NetworkParserReq; }
    }

    verification def VerifyGpuParser {
        doc /* Verify bounded 16-device vendor-neutral GPU parser. */
        @VerificationTrace {
            requirementId = "VTOP-003-03";
            parentRequirementId = "VTOP-003";
            subsystem = "vtop";
            status = "verified";
            targetPhase = "Phase 3";
            component = "userspace/programs/vtop/src/GpuParser.cpp";
            smtProof = "userspace/programs/vtop/verification/smt/telemetry_bounds_proof.py";
            bmcProof = "";
            tlaModel = "";
            runtimeTest = "userspace/programs/vtop/tests/VtopTest.cpp";
        }
        objective { verify requirement req : GpuParserReq; }
    }

    verification def VerifyDomainIsolation {
        doc /* Verify optional endpoint fault isolation via Z3 SMT and resilience tests. */
        @VerificationTrace {
            requirementId = "VTOP-003-04";
            parentRequirementId = "VTOP-003";
            subsystem = "vtop";
            status = "verified";
            targetPhase = "Phase 3";
            component = "userspace/programs/vtop/src/TelemetryReader.cpp";
            smtProof = "userspace/programs/vtop/verification/smt/domain_isolation_proof.py";
            bmcProof = "";
            tlaModel = "";
            runtimeTest = "userspace/programs/vtop/tests/VtopTest.cpp";
        }
        objective { verify requirement req : DomainIsolationReq; }
    }

    verification def VerifyVtop004 {
        doc /* Parent trace for VTOP-004 compute, device rate, and GPU aggregators. */
        @VerificationTrace {
            requirementId = "VTOP-004";
            subsystem = "vtop";
            status = "verified";
            targetPhase = "Phase 3";
            component = "userspace/programs/vtop/include/vtop/MetricsTypes.hpp, userspace/programs/vtop/include/vtop/MetricsEngine.hpp, userspace/programs/vtop/src/CpuMemoryMetrics.cpp, userspace/programs/vtop/src/DeviceRateMetrics.cpp, userspace/programs/vtop/src/GpuMetrics.cpp";
            smtProof = "userspace/programs/vtop/verification/smt/metrics_invariants_proof.py";
            bmcProof = "";
            tlaModel = "";
            runtimeTest = "userspace/programs/vtop/tests/VtopTest.cpp";
        }
        objective { verify requirement req : MonotonicRateAggregation; }
    }

    verification def VerifyComputeMetrics {
        doc /* Verify clamped CPU, memory, and swap utilisation calculations. */
        @VerificationTrace {
            requirementId = "VTOP-004-01";
            parentRequirementId = "VTOP-004";
            subsystem = "vtop";
            status = "verified";
            targetPhase = "Phase 3";
            component = "userspace/programs/vtop/src/CpuMemoryMetrics.cpp";
            smtProof = "userspace/programs/vtop/verification/smt/metrics_invariants_proof.py";
            bmcProof = "";
            tlaModel = "";
            runtimeTest = "userspace/programs/vtop/tests/VtopTest.cpp";
        }
        objective { verify requirement req : ComputeMetricsReq; }
    }

    verification def VerifyDeviceRates {
        doc /* Verify overflow-safe storage and network delta rate calculations. */
        @VerificationTrace {
            requirementId = "VTOP-004-02";
            parentRequirementId = "VTOP-004";
            subsystem = "vtop";
            status = "verified";
            targetPhase = "Phase 3";
            component = "userspace/programs/vtop/src/DeviceRateMetrics.cpp";
            smtProof = "userspace/programs/vtop/verification/smt/metrics_invariants_proof.py";
            bmcProof = "";
            tlaModel = "";
            runtimeTest = "userspace/programs/vtop/tests/VtopTest.cpp";
        }
        objective { verify requirement req : DeviceRateMetricsReq; }
    }

    verification def VerifyGpuMetrics {
        doc /* Verify vendor-neutral GPU metric normalisation within 5 ms. */
        @VerificationTrace {
            requirementId = "VTOP-004-03";
            parentRequirementId = "VTOP-004";
            subsystem = "vtop";
            status = "verified";
            targetPhase = "Phase 3";
            component = "userspace/programs/vtop/src/GpuMetrics.cpp";
            smtProof = "userspace/programs/vtop/verification/smt/metrics_invariants_proof.py";
            bmcProof = "";
            tlaModel = "";
            runtimeTest = "userspace/programs/vtop/tests/VtopTest.cpp";
        }
        objective { verify requirement req : GpuMetricsReq; }
    }

    verification def VerifyVtop005 {
        doc /* Parent trace for VTOP-005 process model and fixed-capacity ring history. */
        @VerificationTrace {
            requirementId = "VTOP-005";
            subsystem = "vtop";
            status = "verified";
            targetPhase = "Phase 3";
            component = "userspace/programs/vtop/include/vtop/MetricsTypes.hpp, userspace/programs/vtop/src/ProcessModel.cpp, userspace/programs/vtop/src/MetricHistory.cpp";
            smtProof = "userspace/programs/vtop/verification/smt/metrics_invariants_proof.py";
            bmcProof = "";
            tlaModel = "";
            runtimeTest = "userspace/programs/vtop/tests/VtopTest.cpp";
        }
        objective { verify requirement req : ProcessModelAndHistory; }
    }

    verification def VerifyProcessModel {
        doc /* Verify deterministic process sorting and case-insensitive filtering. */
        @VerificationTrace {
            requirementId = "VTOP-005-01";
            parentRequirementId = "VTOP-005";
            subsystem = "vtop";
            status = "verified";
            targetPhase = "Phase 3";
            component = "userspace/programs/vtop/src/ProcessModel.cpp";
            smtProof = "userspace/programs/vtop/verification/smt/metrics_invariants_proof.py";
            bmcProof = "";
            tlaModel = "";
            runtimeTest = "userspace/programs/vtop/tests/VtopTest.cpp";
        }
        objective { verify requirement req : ProcessModelReq; }
    }

    verification def VerifyMetricHistory {
        doc /* Verify fixed 240-sample ring buffers with zero per-tick allocations. */
        @VerificationTrace {
            requirementId = "VTOP-005-02";
            parentRequirementId = "VTOP-005";
            subsystem = "vtop";
            status = "verified";
            targetPhase = "Phase 3";
            component = "userspace/programs/vtop/src/MetricHistory.cpp";
            smtProof = "userspace/programs/vtop/verification/smt/metrics_invariants_proof.py";
            bmcProof = "";
            tlaModel = "";
            runtimeTest = "userspace/programs/vtop/tests/VtopTest.cpp";
        }
        objective { verify requirement req : MetricHistoryReq; }
    }

    verification def VerifyVtop006 {
        doc /* Parent trace for VTOP-006 dashboard compute, device, process, and reliability panels. */
        @VerificationTrace {
            requirementId = "VTOP-006";
            subsystem = "vtop";
            status = "runtime";
            targetPhase = "Phase 3";
            component = "userspace/programs/vtop/include/vtop/DashboardView.hpp, userspace/programs/vtop/src/ComputePanel.cpp, userspace/programs/vtop/src/DevicePanels.cpp, userspace/programs/vtop/src/ProcessReliabilityPanel.cpp";
            smtProof = "";
            bmcProof = "";
            tlaModel = "";
            runtimeTest = "userspace/programs/vtop/tests/VtopTest.cpp";
        }
        objective { verify requirement req : DashboardPanels; }
    }

    verification def VerifyComputePanel {
        doc /* Verify compute panel header, mode badges, CPU bars, and memory rendering. */
        @VerificationTrace {
            requirementId = "VTOP-006-01";
            parentRequirementId = "VTOP-006";
            subsystem = "vtop";
            status = "runtime";
            targetPhase = "Phase 3";
            component = "userspace/programs/vtop/src/ComputePanel.cpp";
            smtProof = "";
            bmcProof = "";
            tlaModel = "";
            runtimeTest = "userspace/programs/vtop/tests/VtopTest.cpp";
        }
        objective { verify requirement req : ComputePanelReq; }
    }

    verification def VerifyDevicePanels {
        doc /* Verify GPU, storage, and network panels plus unavailable placeholders. */
        @VerificationTrace {
            requirementId = "VTOP-006-02";
            parentRequirementId = "VTOP-006";
            subsystem = "vtop";
            status = "runtime";
            targetPhase = "Phase 3";
            component = "userspace/programs/vtop/src/DevicePanels.cpp";
            smtProof = "";
            bmcProof = "";
            tlaModel = "";
            runtimeTest = "userspace/programs/vtop/tests/VtopTest.cpp";
        }
        objective { verify requirement req : DevicePanelsReq; }
    }

    verification def VerifyOperationsPanel {
        doc /* Verify sortable process table and VictoriOS reliability summary rendering. */
        @VerificationTrace {
            requirementId = "VTOP-006-03";
            parentRequirementId = "VTOP-006";
            subsystem = "vtop";
            status = "runtime";
            targetPhase = "Phase 3";
            component = "userspace/programs/vtop/src/ProcessReliabilityPanel.cpp";
            smtProof = "";
            bmcProof = "";
            tlaModel = "";
            runtimeTest = "userspace/programs/vtop/tests/VtopTest.cpp";
        }
        objective { verify requirement req : OperationsPanelReq; }
    }

    verification def VerifyVtop007 {
        doc /* Parent trace for VTOP-007 view router, layout fallback, and accessible alerts. */
        @VerificationTrace {
            requirementId = "VTOP-007";
            subsystem = "vtop";
            status = "runtime";
            targetPhase = "Phase 3";
            component = "userspace/programs/vtop/include/vtop/DashboardView.hpp, userspace/programs/vtop/include/vtop/AlertFormatter.hpp, userspace/programs/vtop/src/DashboardView.cpp, userspace/programs/vtop/src/AlertFormatter.cpp";
            smtProof = "";
            bmcProof = "";
            tlaModel = "";
            runtimeTest = "userspace/programs/vtop/tests/VtopTest.cpp";
        }
        objective { verify requirement req : DashboardViewsAndAlerts; }
    }

    verification def VerifyViewRouter {
        doc /* Verify overview and six zoomed domain views across standard viewports. */
        @VerificationTrace {
            requirementId = "VTOP-007-01";
            parentRequirementId = "VTOP-007";
            subsystem = "vtop";
            status = "runtime";
            targetPhase = "Phase 3";
            component = "userspace/programs/vtop/src/DashboardView.cpp";
            smtProof = "";
            bmcProof = "";
            tlaModel = "";
            runtimeTest = "userspace/programs/vtop/tests/VtopTest.cpp";
        }
        objective { verify requirement req : ViewRouterReq; }
    }

    verification def VerifyLayoutAdapter {
        doc /* Verify graceful degradation and resize notice below 80 by 24 viewports. */
        @VerificationTrace {
            requirementId = "VTOP-007-02";
            parentRequirementId = "VTOP-007";
            subsystem = "vtop";
            status = "runtime";
            targetPhase = "Phase 3";
            component = "userspace/programs/vtop/src/DashboardView.cpp";
            smtProof = "";
            bmcProof = "";
            tlaModel = "";
            runtimeTest = "userspace/programs/vtop/tests/VtopTest.cpp";
        }
        objective { verify requirement req : LayoutAdapterReq; }
    }

    verification def VerifyAlertFormatter {
        doc /* Verify accessible WARN and CRIT markers alongside colour styles. */
        @VerificationTrace {
            requirementId = "VTOP-007-03";
            parentRequirementId = "VTOP-007";
            subsystem = "vtop";
            status = "runtime";
            targetPhase = "Phase 3";
            component = "userspace/programs/vtop/src/AlertFormatter.cpp";
            smtProof = "";
            bmcProof = "";
            tlaModel = "";
            runtimeTest = "userspace/programs/vtop/tests/VtopTest.cpp";
        }
        objective { verify requirement req : AlertFormatterReq; }
    }

    verification def VerifyVtop008 {
        doc /* Parent trace for VTOP-008 CLI argument validation and snapshot writer. */
        @VerificationTrace {
            requirementId = "VTOP-008";
            subsystem = "vtop";
            status = "runtime";
            targetPhase = "Phase 3";
            component = "userspace/programs/vtop/include/vtop/CliOptions.hpp, userspace/programs/vtop/include/vtop/SnapshotWriter.hpp, userspace/programs/vtop/src/CliOptions.cpp, userspace/programs/vtop/src/SnapshotWriter.cpp";
            smtProof = "";
            bmcProof = "";
            tlaModel = "";
            runtimeTest = "userspace/programs/vtop/tests/VtopTest.cpp";
        }
        objective { verify requirement req : CliAndSnapshots; }
    }

    verification def VerifyCliParser {
        doc /* Verify CLI option validation, intervals, NO_COLOR, and exit code 2. */
        @VerificationTrace {
            requirementId = "VTOP-008-01";
            parentRequirementId = "VTOP-008";
            subsystem = "vtop";
            status = "runtime";
            targetPhase = "Phase 3";
            component = "userspace/programs/vtop/src/CliOptions.cpp";
            smtProof = "";
            bmcProof = "";
            tlaModel = "";
            runtimeTest = "userspace/programs/vtop/tests/VtopTest.cpp";
        }
        objective { verify requirement req : CliParserReq; }
    }

    verification def VerifySnapshotWriter {
        doc /* Verify plain-text and JSON --once snapshots without terminal mutation. */
        @VerificationTrace {
            requirementId = "VTOP-008-02";
            parentRequirementId = "VTOP-008";
            subsystem = "vtop";
            status = "runtime";
            targetPhase = "Phase 3";
            component = "userspace/programs/vtop/src/SnapshotWriter.cpp";
            smtProof = "";
            bmcProof = "";
            tlaModel = "";
            runtimeTest = "userspace/programs/vtop/tests/VtopTest.cpp";
        }
        objective { verify requirement req : SnapshotWriterReq; }
    }

    verification def VerifyVtop009 {
        doc /* Parent trace for VTOP-009 read-only default mode and guarded interactivity. */
        @VerificationTrace {
            requirementId = "VTOP-009";
            subsystem = "vtop";
            status = "verified";
            targetPhase = "Phase 3";
            component = "userspace/programs/vtop/include/vtop/DashboardView.hpp, userspace/programs/vtop/include/vtop/InteractionController.hpp, userspace/programs/vtop/src/InteractionController.cpp, userspace/programs/vtop/src/ProcessSignaller.cpp";
            smtProof = "";
            bmcProof = "";
            tlaModel = "userspace/programs/vtop/verification/tla/InteractionSafety.tla";
            runtimeTest = "userspace/programs/vtop/tests/VtopTest.cpp";
        }
        objective { verify requirement req : GuardedInteractivity; }
    }

    verification def VerifyReadOnlyMode {
        doc /* Verify read-only default mode and strict signal blocking via TLA+ and tests. */
        @VerificationTrace {
            requirementId = "VTOP-009-01";
            parentRequirementId = "VTOP-009";
            subsystem = "vtop";
            status = "verified";
            targetPhase = "Phase 3";
            component = "userspace/programs/vtop/src/InteractionController.cpp";
            smtProof = "";
            bmcProof = "";
            tlaModel = "userspace/programs/vtop/verification/tla/InteractionSafety.tla";
            runtimeTest = "userspace/programs/vtop/tests/VtopTest.cpp";
        }
        objective { verify requirement req : ReadOnlyModeReq; }
    }

    verification def VerifyInteractiveNavigation {
        doc /* Verify interactive view switching, pause, scroll, sort, filter, help, and read-only return. */
        @VerificationTrace {
            requirementId = "VTOP-009-02";
            parentRequirementId = "VTOP-009";
            subsystem = "vtop";
            status = "verified";
            targetPhase = "Phase 3";
            component = "userspace/programs/vtop/src/InteractionController.cpp";
            smtProof = "";
            bmcProof = "";
            tlaModel = "userspace/programs/vtop/verification/tla/InteractionSafety.tla";
            runtimeTest = "userspace/programs/vtop/tests/VtopTest.cpp";
        }
        objective { verify requirement req : InteractiveNavigationReq; }
    }

    verification def VerifyProcessSignaller {
        doc /* Verify interactive confirmation gate and PID 1 / self protection via TLA+ and tests. */
        @VerificationTrace {
            requirementId = "VTOP-009-03";
            parentRequirementId = "VTOP-009";
            subsystem = "vtop";
            status = "verified";
            targetPhase = "Phase 3";
            component = "userspace/programs/vtop/src/ProcessSignaller.cpp";
            smtProof = "";
            bmcProof = "";
            tlaModel = "userspace/programs/vtop/verification/tla/InteractionSafety.tla";
            runtimeTest = "userspace/programs/vtop/tests/VtopTest.cpp";
        }
        objective { verify requirement req : ProcessSignallerReq; }
    }

    verification def VerifyVtop010 {
        doc /* Parent trace for VTOP-010 runtime loop, entry point, and SI resource budgets. */
        @VerificationTrace {
            requirementId = "VTOP-010";
            subsystem = "vtop";
            status = "runtime";
            targetPhase = "Phase 3";
            component = "userspace/programs/vtop/include/vtop/VtopApp.hpp, userspace/programs/vtop/src/VtopApp.cpp, userspace/programs/vtop/src/main.cpp";
            smtProof = "";
            bmcProof = "";
            tlaModel = "";
            runtimeTest = "userspace/programs/vtop/tests/VtopTest.cpp";
        }
        objective { verify requirement req : RuntimeResourceBudgets; }
    }

    verification def VerifyAppLoopBudget {
        doc /* Verify 100 ms startup and 16 MB RSS memory ceiling. */
        @VerificationTrace {
            requirementId = "VTOP-010-01";
            parentRequirementId = "VTOP-010";
            subsystem = "vtop";
            status = "runtime";
            targetPhase = "Phase 3";
            component = "userspace/programs/vtop/src/VtopApp.cpp";
            smtProof = "";
            bmcProof = "";
            tlaModel = "";
            runtimeTest = "userspace/programs/vtop/tests/VtopTest.cpp";
        }
        objective { verify requirement req : AppLoopBudgetReq; }
    }

    verification def VerifyMainCpuBudget {
        doc /* Verify entry point wiring and sub-2-percent steady-state CPU usage. */
        @VerificationTrace {
            requirementId = "VTOP-010-02";
            parentRequirementId = "VTOP-010";
            subsystem = "vtop";
            status = "runtime";
            targetPhase = "Phase 3";
            component = "userspace/programs/vtop/src/main.cpp";
            smtProof = "";
            bmcProof = "";
            tlaModel = "";
            runtimeTest = "userspace/programs/vtop/tests/VtopTest.cpp";
        }
        objective { verify requirement req : MainEntryCpuBudgetReq; }
    }

    verification def VerifyVtop011 {
        doc /* Parent trace for VTOP-011 acyclic build and full eleven-discipline assurance. */
        @VerificationTrace {
            requirementId = "VTOP-011";
            subsystem = "vtop";
            status = "verified";
            targetPhase = "Phase 3";
            component = "userspace/programs/vtop/CMakeLists.txt, userspace/programs/vtop/include/vtop/TelemetryTypes.hpp";
            smtProof = "userspace/programs/vtop/verification/smt/metrics_invariants_proof.py";
            bmcProof = "";
            tlaModel = "userspace/programs/vtop/verification/tla/InteractionSafety.tla";
            runtimeTest = "userspace/programs/vtop/tests/VtopTest.cpp";
        }
        objective { verify requirement req : VtopAssuranceAndBuild; }
    }

    verification def VerifyVtopBuild {
        doc /* Verify acyclic vtop -> tui build linkage and strict C++23 warning hygiene. */
        @VerificationTrace {
            requirementId = "VTOP-011-01";
            parentRequirementId = "VTOP-011";
            subsystem = "vtop";
            status = "runtime";
            targetPhase = "Phase 3";
            component = "userspace/programs/vtop/CMakeLists.txt";
            smtProof = "";
            bmcProof = "";
            tlaModel = "";
            runtimeTest = "userspace/programs/vtop/tests/VtopTest.cpp";
        }
        objective { verify requirement req : VtopBuildReq; }
    }

    verification def VerifyVtopSuite {
        doc /* Verify full eleven-discipline host suite and formal proofs for vtop. */
        @VerificationTrace {
            requirementId = "VTOP-011-02";
            parentRequirementId = "VTOP-011";
            subsystem = "vtop";
            status = "verified";
            targetPhase = "Phase 3";
            component = "userspace/programs/vtop/include/vtop/TelemetryTypes.hpp";
            smtProof = "userspace/programs/vtop/verification/smt/metrics_invariants_proof.py";
            bmcProof = "";
            tlaModel = "userspace/programs/vtop/verification/tla/InteractionSafety.tla";
            runtimeTest = "userspace/programs/vtop/tests/VtopTest.cpp";
        }
        objective { verify requirement req : VtopVerificationSuiteReq; }
    }
}
