------------------------------ MODULE Ellesmere ------------------------------
(*
 * Formal state-machine model for userspace/drivers/gpu/amd/ellesmere.
 * Models PCIe init, GOP preservation, ring readiness, soft reset, and errors.
 *)
EXTENDS Naturals, TLC

CONSTANT MaxPolls

States == {"Uninitialized", "Init", "Ready", "Resetting", "Error"}

VARIABLES
    state,
    polls,
    gopPreserved,
    ringsClean

vars == <<state, polls, gopPreserved, ringsClean>>

Init ==
    /\ state = "Uninitialized"
    /\ polls = 0
    /\ gopPreserved = TRUE
    /\ ringsClean = TRUE

BeginInit ==
    /\ state = "Uninitialized"
    /\ state' = "Init"
    /\ polls' = 0
    /\ gopPreserved' = TRUE
    /\ ringsClean' = TRUE

FinishInit ==
    /\ state = "Init"
    /\ gopPreserved = TRUE
    /\ state' = "Ready"
    /\ ringsClean' = TRUE
    /\ UNCHANGED <<polls, gopPreserved>>

InitFail ==
    /\ state = "Init"
    /\ state' = "Error"
    /\ ringsClean' = TRUE
    /\ UNCHANGED <<polls, gopPreserved>>

StartReset ==
    /\ state = "Ready"
    /\ state' = "Resetting"
    /\ polls' = 0
    /\ ringsClean' = FALSE
    /\ UNCHANGED gopPreserved

PollReset ==
    /\ state = "Resetting"
    /\ polls < MaxPolls
    /\ polls' = polls + 1
    /\ UNCHANGED <<state, gopPreserved, ringsClean>>

ResetComplete ==
    /\ state = "Resetting"
    /\ state' = "Ready"
    /\ polls' = 0
    /\ ringsClean' = TRUE
    /\ UNCHANGED gopPreserved

ResetTimeout ==
    /\ state = "Resetting"
    /\ polls = MaxPolls
    /\ state' = "Error"
    /\ ringsClean' = FALSE
    /\ UNCHANGED <<polls, gopPreserved>>

Stutter == UNCHANGED vars

Next ==
    \/ BeginInit
    \/ FinishInit
    \/ InitFail
    \/ StartReset
    \/ PollReset
    \/ ResetComplete
    \/ ResetTimeout
    \/ Stutter

Spec ==
    Init /\ [][Next]_vars

TypeOK ==
    /\ state \in States
    /\ polls \in 0..MaxPolls
    /\ gopPreserved \in BOOLEAN
    /\ ringsClean \in BOOLEAN

PollsBoundedInv ==
    polls <= MaxPolls

ReadyRequiresCleanRingsInv ==
    (state = "Ready") => (gopPreserved = TRUE /\ ringsClean = TRUE)

ResettingNotCleanInv ==
    (state = "Resetting") => (ringsClean = FALSE /\ polls <= MaxPolls)

=============================================================================
