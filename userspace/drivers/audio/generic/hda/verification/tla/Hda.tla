-------------------------------- MODULE Hda --------------------------------
(*
 * Formal state-machine model for userspace/drivers/audio/generic/hda.
 * Models controller reset, CORB/RIRB bring-up, output streaming, and errors.
 *)
EXTENDS Naturals, TLC

CONSTANT MaxPolls

States == {"Uninitialized", "Resetting", "Ready", "Streaming", "Error"}

VARIABLES
    state,
    polls,
    ringsActive,
    streamOn

vars == <<state, polls, ringsActive, streamOn>>

Init ==
    /\ state = "Uninitialized"
    /\ polls = 0
    /\ ringsActive = FALSE
    /\ streamOn = FALSE

StartReset ==
    /\ state = "Uninitialized"
    /\ state' = "Resetting"
    /\ polls' = 0
    /\ UNCHANGED <<ringsActive, streamOn>>

PollReset ==
    /\ state = "Resetting"
    /\ polls < MaxPolls
    /\ polls' = polls + 1
    /\ UNCHANGED <<state, ringsActive, streamOn>>

ResetTimeout ==
    /\ state = "Resetting"
    /\ polls = MaxPolls
    /\ state' = "Error"
    /\ ringsActive' = FALSE
    /\ streamOn' = FALSE
    /\ UNCHANGED polls

FinishInit ==
    /\ state = "Resetting"
    /\ state' = "Ready"
    /\ ringsActive' = TRUE
    /\ streamOn' = FALSE
    /\ UNCHANGED polls

StartStream ==
    /\ state = "Ready"
    /\ ringsActive = TRUE
    /\ state' = "Streaming"
    /\ streamOn' = TRUE
    /\ UNCHANGED <<polls, ringsActive>>

StopStream ==
    /\ state = "Streaming"
    /\ state' = "Ready"
    /\ streamOn' = FALSE
    /\ UNCHANGED <<polls, ringsActive>>

Stutter == UNCHANGED vars

Next ==
    \/ StartReset
    \/ PollReset
    \/ ResetTimeout
    \/ FinishInit
    \/ StartStream
    \/ StopStream
    \/ Stutter

Spec ==
    Init /\ [][Next]_vars

TypeOK ==
    /\ state \in States
    /\ polls \in 0..MaxPolls
    /\ ringsActive \in BOOLEAN
    /\ streamOn \in BOOLEAN

PollsBoundedInv ==
    polls <= MaxPolls

StreamingRequiresRingsInv ==
    (state = "Streaming") => (ringsActive = TRUE /\ streamOn = TRUE)

ErrorQuietInv ==
    (state = "Error") => (ringsActive = FALSE /\ streamOn = FALSE)

=============================================================================
