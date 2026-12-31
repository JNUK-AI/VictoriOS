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
    routed,
    dmaQuiesced

vars == <<state, polls, osOwned, routed, dmaQuiesced>>

Init ==
    /\ state = "Uninitialized"
    /\ polls = 0
    /\ osOwned = FALSE
    /\ routed = FALSE
    /\ dmaQuiesced = TRUE

BeginHandoff ==
    /\ state = "Uninitialized"
    /\ state' = "Handoff"
    /\ polls' = 0
    /\ UNCHANGED <<osOwned, routed, dmaQuiesced>>

PollHandoff ==
    /\ state = "Handoff"
    /\ polls < MaxPolls
    /\ polls' = polls + 1
    /\ UNCHANGED <<state, osOwned, routed, dmaQuiesced>>

FinishHandoff ==
    /\ state = "Handoff"
    /\ state' = "Resetting"
    /\ osOwned' = TRUE
    /\ polls' = 0
    /\ UNCHANGED <<routed, dmaQuiesced>>

HandoffTimeout ==
    /\ state = "Handoff"
    /\ polls = MaxPolls
    /\ state' = "Error"
    /\ routed' = FALSE
    /\ UNCHANGED <<polls, osOwned, dmaQuiesced>>

FinishReset ==
    /\ state = "Resetting"
    /\ osOwned = TRUE
    /\ state' = "Ready"
    /\ routed' = TRUE
    /\ dmaQuiesced' = TRUE
    /\ UNCHANGED <<polls, osOwned>>

QuiesceFail ==
    /\ state = "Ready"
    /\ state' = "Error"
    /\ dmaQuiesced' = FALSE
    /\ UNCHANGED <<polls, osOwned, routed>>

ReleaseCompanion ==
    /\ state = "Ready"
    /\ dmaQuiesced = TRUE
    /\ routed' = FALSE
    /\ state' = "Uninitialized"
    /\ UNCHANGED <<polls, osOwned, dmaQuiesced>>

Stutter == UNCHANGED vars

Next ==
    \/ BeginHandoff
    \/ PollHandoff
    \/ FinishHandoff
    \/ HandoffTimeout
    \/ FinishReset
    \/ QuiesceFail
    \/ ReleaseCompanion
    \/ Stutter

Spec ==
    Init /\ [][Next]_vars

TypeOK ==
    /\ state \in States
    /\ polls \in 0..MaxPolls
    /\ osOwned \in BOOLEAN
    /\ routed \in BOOLEAN
    /\ dmaQuiesced \in BOOLEAN

PollsBoundedInv ==
    polls <= MaxPolls

ReadyRequiresOsOwnedInv ==
    (state = "Ready") => (osOwned = TRUE /\ dmaQuiesced = TRUE)

ErrorUnroutedInv ==
    (state = "Error") => (routed = FALSE \/ dmaQuiesced = FALSE)

=============================================================================
