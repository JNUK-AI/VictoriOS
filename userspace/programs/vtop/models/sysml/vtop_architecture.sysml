package VtopBlocks {
    doc /* VictoriOS unified CLI host inspection program under userspace/programs/vtop/. */
    private import TuiBlocks::*;

    port def ProcFsReadPort {
        doc /* Read-only procfs file acquisition port. */
    }

    port def SignalControlPort {
        doc /* Guarded POSIX kill signal dispatch port. */
    }

    part def TelemetrySubsystemPart {
        doc /* Bounded procfs readers and parsers for compute, reliability, storage, network, and GPU snapshots. */
        port procFs : ProcFsReadPort;
    }

    part def MetricsEnginePart {
        doc /* Monotonic delta calculators, process sorter and filter, and 240-sample fixed ring buffers. */
    }

    part def DashboardViewPart {
        doc /* Multi-panel visual dashboard and six zoomed domain views built over userspace/libs/tui/. */
        part tuiLib : TuiLibrary;
    }

    part def CliAndInteractivityPart {
        doc /* CLI parser, --once text/JSON snapshot writer, read-only default controller, and guarded signaller. */
        port signals : SignalControlPort;
    }

    action def SampleAndRenderAction {
        doc /* Acquire one procfs snapshot, compute rates and history, and render one diffed frame or snapshot. */
    }

    part def VtopProgram {
        doc /* Top-level VictoriOS vtop program linking only userspace/libs/tui/. */
        part telemetry : TelemetrySubsystemPart;
        part metrics : MetricsEnginePart;
        part dashboard : DashboardViewPart;
        part control : CliAndInteractivityPart;
        action sampleAndRender : SampleAndRenderAction;
    }
}
