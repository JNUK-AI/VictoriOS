----------------------------- MODULE XeonImcEdac -----------------------------
(*
 * Formal state-machine model for userspace/drivers/ras/intel/xeon_imc_edac.
 * Models init, channel ECC/thermal sampling, degraded alarm state, and reset.
 *)
EXTENDS Naturals, TLC

States == {"Uninitialized", "Ready", "Degraded", "Error"}

VARIABLES
    state,
    alarmLatched,
    corrCount

vars == <<state, alarmLatched, corrCount>>

Init ==
    /\ state = "Uninitialized"
    /\ alarmLatched = FALSE
    /\ corrCount = 0

FinishInit ==
    /\ state = "Uninitialized"
    /\ state' = "Ready"
    /\ UNCHANGED <<alarmLatched, corrCount>>

SampleNormal ==
    /\ state = "Ready"
    /\ UNCHANGED vars

SampleDegraded ==
    /\ state = "Ready"
    /\ state' = "Degraded"
    /\ alarmLatched' = TRUE
    /\ corrCount' = corrCount + 1

ClearCounters ==
    /\ state = "Degraded"
    /\ corrCount' = 0
    /\ alarmLatched' = FALSE
    /\ state' = "Ready"

AccessFail ==
    /\ state \in {"Ready", "Degraded"}
    /\ state' = "Error"
    /\ alarmLatched' = FALSE
    /\ UNCHANGED corrCount

Stutter == UNCHANGED vars

Next ==
    \/ FinishInit
    \/ SampleNormal
    \/ SampleDegraded
    \/ ClearCounters
    \/ AccessFail
    \/ Stutter

Spec ==
    Init /\ [][Next]_vars

TypeOK ==
    /\ state \in States
    /\ alarmLatched \in BOOLEAN
    /\ corrCount \in Nat

DegradedHasAlarmInv ==
    (state = "Degraded") => (alarmLatched = TRUE /\ corrCount > 0)

ReadyNoAlarmInv ==
    (state = "Ready") => (alarmLatched = FALSE)

=============================================================================
