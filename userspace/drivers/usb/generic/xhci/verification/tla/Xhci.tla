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
    running,
    inFlight

vars == <<state, polls, cycle, running, inFlight>>

Init ==
    /\ state = "Uninitialized"
    /\ polls = 0
    /\ cycle = 1
    /\ running = FALSE
    /\ inFlight = 0

BeginHalt ==
    /\ state = "Uninitialized"
    /\ state' = "Halting"
    /\ polls' = 0
    /\ UNCHANGED <<cycle, running, inFlight>>

PollStep ==
    /\ state \in {"Halting", "Resetting"}
    /\ polls < MaxPolls
    /\ polls' = polls + 1
    /\ UNCHANGED <<state, cycle, running, inFlight>>

HaltDone ==
    /\ state = "Halting"
    /\ state' = "Resetting"
    /\ polls' = 0
    /\ UNCHANGED <<cycle, running, inFlight>>

ResetDone ==
    /\ state = "Resetting"
    /\ state' = "Ready"
    /\ running' = TRUE
    /\ inFlight' = 0
    /\ UNCHANGED <<polls, cycle>>

PollTimeout ==
    /\ state \in {"Halting", "Resetting"}
    /\ polls = MaxPolls
    /\ state' = "Error"
    /\ running' = FALSE
    /\ UNCHANGED <<polls, cycle, inFlight>>

EnqueueCmd ==
    /\ state = "Ready"
    /\ inFlight < 15
    /\ inFlight' = inFlight + 1
    /\ UNCHANGED <<state, polls, cycle, running>>

CompleteCmd ==
    /\ state = "Ready"
    /\ inFlight > 0
    /\ inFlight' = inFlight - 1
    /\ UNCHANGED <<state, polls, cycle, running>>

ToggleCycle ==
    /\ state = "Ready"
    /\ cycle' = 1 - cycle
    /\ UNCHANGED <<state, polls, running, inFlight>>

Stutter == UNCHANGED vars

Next ==
    \/ BeginHalt
    \/ PollStep
    \/ HaltDone
    \/ ResetDone
    \/ PollTimeout
    \/ EnqueueCmd
    \/ CompleteCmd
    \/ ToggleCycle
    \/ Stutter

Spec ==
    Init /\ [][Next]_vars

TypeOK ==
    /\ state \in States
    /\ polls \in 0..MaxPolls
    /\ cycle \in {0, 1}
    /\ running \in BOOLEAN
    /\ inFlight \in 0..15

PollsBoundedInv ==
    polls <= MaxPolls

ReadyRunningInv ==
    (state = "Ready") => (running = TRUE)

ErrorStoppedInv ==
    (state = "Error") => (running = FALSE)

CmdRingBoundedInv ==
    inFlight <= 15

=============================================================================
