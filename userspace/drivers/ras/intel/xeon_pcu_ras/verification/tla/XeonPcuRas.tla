------------------------------ MODULE XeonPcuRas ------------------------------
(*
 * Formal state-machine model for userspace/drivers/ras/intel/xeon_pcu_ras.
 * Models init, thermal/power/reset alarm capture, sticky clear, and errors.
 *)
EXTENDS Naturals, TLC

States == {"Uninitialized", "Ready", "Alarmed", "Error"}

VARIABLES
    state,
    alarmLatched,
    stickyMask

vars == <<state, alarmLatched, stickyMask>>

Init ==
    /\ state = "Uninitialized"
    /\ alarmLatched = FALSE
    /\ stickyMask = 0

FinishInit ==
    /\ state = "Uninitialized"
    /\ state' = "Ready"
    /\ UNCHANGED <<alarmLatched, stickyMask>>

CaptureAlarm ==
    /\ state = "Ready"
    /\ state' = "Alarmed"
    /\ alarmLatched' = TRUE
    /\ stickyMask' \in {1, 2, 3}

ClearAlarm ==
    /\ state = "Alarmed"
    /\ stickyMask > 0
    /\ state' = "Ready"
    /\ alarmLatched' = FALSE
    /\ stickyMask' = 0

AccessFail ==
    /\ state \in {"Ready", "Alarmed"}
    /\ state' = "Error"
    /\ alarmLatched' = FALSE
    /\ stickyMask' = 0

Stutter == UNCHANGED vars

Next ==
    \/ FinishInit
    \/ CaptureAlarm
    \/ ClearAlarm
    \/ AccessFail
    \/ Stutter

Spec ==
    Init /\ [][Next]_vars

TypeOK ==
    /\ state \in States
    /\ alarmLatched \in BOOLEAN
    /\ stickyMask \in 0..3

AlarmedHasMaskInv ==
    (state = "Alarmed") => (alarmLatched = TRUE /\ stickyMask > 0)

ReadyClearedInv ==
    (state = "Ready") => (alarmLatched = FALSE /\ stickyMask = 0)

=============================================================================
