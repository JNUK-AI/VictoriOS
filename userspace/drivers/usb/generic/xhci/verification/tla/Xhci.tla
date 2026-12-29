-------------------------------- MODULE Xhci --------------------------------
(*
 * Formal state-machine model for userspace/drivers/usb/generic/xhci.
 * Models bounded halt/reset, ring setup, command cycle toggling, and error state.
 *)
EXTENDS Naturals, TLC

CONSTANT MaxPolls

States == {"Uninitialized", "Halting", "Resetting", "Ready", "Error"}

VARIABLES
    state,
    polls,
    cycle,
    running

vars == <<state, polls, cycle, running>>

Init ==
    /\ state = "Uninitialized"
    /\ polls = 0
    /\ cycle = 1
    /\ running = FALSE

BeginHalt ==
    /\ state = "Uninitialized"
    /\ state' = "Halting"
    /\ polls' = 0
    /\ UNCHANGED <<cycle, running>>

PollStep ==
    /\ state \in {"Halting", "Resetting"}
    /\ polls < MaxPolls
    /\ polls' = polls + 1
    /\ UNCHANGED <<state, cycle, running>>

HaltDone ==
    /\ state = "Halting"
    /\ state' = "Resetting"
    /\ polls' = 0
    /\ UNCHANGED <<cycle, running>>

ResetDone ==
    /\ state = "Resetting"
    /\ state' = "Ready"
    /\ running' = TRUE
    /\ UNCHANGED <<polls, cycle>>

PollTimeout ==
    /\ state \in {"Halting", "Resetting"}
    /\ polls = MaxPolls
    /\ state' = "Error"
    /\ running' = FALSE
    /\ UNCHANGED <<polls, cycle>>

ToggleCycle ==
    /\ state = "Ready"
    /\ cycle' = 1 - cycle
    /\ UNCHANGED <<state, polls, running>>

Stutter == UNCHANGED vars

Next ==
    \/ BeginHalt
    \/ PollStep
    \/ HaltDone
    \/ ResetDone
    \/ PollTimeout
    \/ ToggleCycle
    \/ Stutter

Spec ==
    Init /\ [][Next]_vars

TypeOK ==
    /\ state \in States
    /\ polls \in 0..MaxPolls
    /\ cycle \in {0, 1}
    /\ running \in BOOLEAN

PollsBoundedInv ==
    polls <= MaxPolls

ReadyRunningInv ==
    (state = "Ready") => (running = TRUE)

ErrorStoppedInv ==
    (state = "Error") => (running = FALSE)

=============================================================================
