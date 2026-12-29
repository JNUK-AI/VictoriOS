------------------------------ MODULE XeonIioRas ------------------------------
(*
 * Formal state-machine model for userspace/drivers/ras/intel/xeon_iio_ras.
 * Models init, global error capture, AER correlation, and sticky clear.
 *)
EXTENDS Naturals, TLC

States == {"Uninitialized", "Ready", "Faulted", "Cleared"}

VARIABLES
    state,
    latched,
    aerCorrelated

vars == <<state, latched, aerCorrelated>>

Init ==
    /\ state = "Uninitialized"
    /\ latched = FALSE
    /\ aerCorrelated = FALSE

FinishInit ==
    /\ state = "Uninitialized"
    /\ state' = "Ready"
    /\ UNCHANGED <<latched, aerCorrelated>>

CaptureFault ==
    /\ state \in {"Ready", "Cleared"}
    /\ state' = "Faulted"
    /\ latched' = TRUE
    /\ aerCorrelated' \in BOOLEAN

ClearFault ==
    /\ state = "Faulted"
    /\ latched = TRUE
    /\ state' = "Cleared"
    /\ latched' = FALSE
    /\ aerCorrelated' = FALSE

Stutter == UNCHANGED vars

Next ==
    \/ FinishInit
    \/ CaptureFault
    \/ ClearFault
    \/ Stutter

Spec ==
    Init /\ [][Next]_vars

TypeOK ==
    /\ state \in States
    /\ latched \in BOOLEAN
    /\ aerCorrelated \in BOOLEAN

FaultedLatchedInv ==
    (state = "Faulted") => (latched = TRUE)

ClearedQuietInv ==
    (state = "Cleared") => (latched = FALSE /\ aerCorrelated = FALSE)

=============================================================================
