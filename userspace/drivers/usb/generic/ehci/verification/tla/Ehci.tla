-------------------------------- MODULE Ehci --------------------------------
(*
 * Formal state-machine model for userspace/drivers/usb/generic/ehci.
 * Models BIOS/OS handoff, bounded halt/reset, CONFIGFLAG routing, and error state.
 *)
EXTENDS Naturals, TLC

CONSTANT MaxPolls

States == {"Uninitialized", "Handoff", "Resetting", "Ready", "Error"}

VARIABLES
    state,
    polls,
    osOwned,
    routed

vars == <<state, polls, osOwned, routed>>

Init ==
    /\ state = "Uninitialized"
    /\ polls = 0
    /\ osOwned = FALSE
    /\ routed = FALSE

BeginHandoff ==
    /\ state = "Uninitialized"
    /\ state' = "Handoff"
    /\ polls' = 0
    /\ UNCHANGED <<osOwned, routed>>

PollHandoff ==
    /\ state = "Handoff"
    /\ polls < MaxPolls
    /\ polls' = polls + 1
    /\ UNCHANGED <<state, osOwned, routed>>

FinishHandoff ==
    /\ state = "Handoff"
    /\ state' = "Resetting"
    /\ osOwned' = TRUE
    /\ polls' = 0
    /\ UNCHANGED routed

HandoffTimeout ==
    /\ state = "Handoff"
    /\ polls = MaxPolls
    /\ state' = "Error"
    /\ routed' = FALSE
    /\ UNCHANGED <<polls, osOwned>>

FinishReset ==
    /\ state = "Resetting"
    /\ osOwned = TRUE
    /\ state' = "Ready"
    /\ routed' = TRUE
    /\ UNCHANGED <<polls, osOwned>>

ReleaseCompanion ==
    /\ state = "Ready"
    /\ routed' = FALSE
    /\ state' = "Uninitialized"
    /\ UNCHANGED <<polls, osOwned>>

Stutter == UNCHANGED vars

Next ==
    \/ BeginHandoff
    \/ PollHandoff
    \/ FinishHandoff
    \/ HandoffTimeout
    \/ FinishReset
    \/ ReleaseCompanion
    \/ Stutter

Spec ==
    Init /\ [][Next]_vars

TypeOK ==
    /\ state \in States
    /\ polls \in 0..MaxPolls
    /\ osOwned \in BOOLEAN
    /\ routed \in BOOLEAN

PollsBoundedInv ==
    polls <= MaxPolls

ReadyRequiresOsOwnedInv ==
    (state = "Ready") => (osOwned = TRUE)

ErrorUnroutedInv ==
    (state = "Error") => (routed = FALSE)

=============================================================================
