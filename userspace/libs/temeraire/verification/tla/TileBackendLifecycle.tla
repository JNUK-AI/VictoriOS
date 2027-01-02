--------------------- MODULE TileBackendLifecycle ---------------------
EXTENDS Naturals

VARIABLES phase, liveHandles, activeBackend, fellBack

vars == <<phase, liveHandles, activeBackend, fellBack>>

Phases == {"Init", "OpenClReady", "CpuFallback", "Closed"}
Backends == {"OpenCl", "CpuSimd"}

Init ==
    /\ phase = "Init"
    /\ liveHandles = 0
    /\ activeBackend = "CpuSimd"
    /\ fellBack = FALSE

OpenClSuccess ==
    /\ phase = "Init"
    /\ phase' = "OpenClReady"
    /\ liveHandles' = 7
    /\ activeBackend' = "OpenCl"
    /\ fellBack' = FALSE

OpenClFailRollback ==
    /\ phase = "Init"
    /\ phase' = "CpuFallback"
    /\ liveHandles' = 0
    /\ activeBackend' = "CpuSimd"
    /\ fellBack' = TRUE

TeardownOpenCl ==
    /\ phase = "OpenClReady"
    /\ phase' = "Closed"
    /\ liveHandles' = 0
    /\ activeBackend' = "CpuSimd"
    /\ UNCHANGED <<fellBack>>

TeardownFallback ==
    /\ phase = "CpuFallback"
    /\ phase' = "Closed"
    /\ liveHandles' = 0
    /\ activeBackend' = "CpuSimd"
    /\ UNCHANGED <<fellBack>>

Stutter ==
    /\ phase = "Closed"
    /\ UNCHANGED vars

Next ==
    \/ OpenClSuccess
    \/ OpenClFailRollback
    \/ TeardownOpenCl
    \/ TeardownFallback
    \/ Stutter

Spec == Init /\ [][Next]_vars

TypeOK ==
    /\ phase \in Phases
    /\ liveHandles \in {0, 7}
    /\ activeBackend \in Backends
    /\ fellBack \in BOOLEAN

ReadyOwnsSevenHandles ==
    (phase = "OpenClReady") <=> (liveHandles = 7 /\ activeBackend = "OpenCl")

ClosedOrFallbackReleasesAll ==
    (phase \in {"Closed", "CpuFallback"}) => (liveHandles = 0 /\ activeBackend = "CpuSimd")
======================================================================
