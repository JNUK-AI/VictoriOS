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
    ringsClean,
    hwBound,
    submittedFence,
    completedFence

vars == <<state, polls, gopPreserved, ringsClean, hwBound, submittedFence, completedFence>>

Init ==
    /\ state = "Uninitialized"
    /\ polls = 0
    /\ gopPreserved = TRUE
    /\ ringsClean = TRUE
    /\ hwBound = FALSE
    /\ submittedFence = 0
    /\ completedFence = 0

BeginInit ==
    /\ state = "Uninitialized"
    /\ state' = "Init"
    /\ polls' = 0
    /\ gopPreserved' = TRUE
    /\ ringsClean' = TRUE
    /\ hwBound' = FALSE
    /\ submittedFence' = 0
    /\ completedFence' = 0

FinishInit ==
    /\ state = "Init"
    /\ gopPreserved = TRUE
    /\ state' = "Ready"
    /\ ringsClean' = TRUE
    /\ UNCHANGED <<polls, gopPreserved, hwBound, submittedFence, completedFence>>

BindHwQueue ==
    /\ state = "Ready"
    /\ hwBound = FALSE
    /\ hwBound' = TRUE
    /\ UNCHANGED <<state, polls, gopPreserved, ringsClean, submittedFence, completedFence>>

SubmitDispatch ==
    /\ state = "Ready"
    /\ hwBound = TRUE
    /\ submittedFence < 4
    /\ submittedFence' = submittedFence + 1
    /\ UNCHANGED <<state, polls, gopPreserved, ringsClean, hwBound, completedFence>>

RetireFence ==
    /\ state = "Ready"
    /\ hwBound = TRUE
    /\ completedFence < submittedFence
    /\ completedFence' = completedFence + 1
    /\ UNCHANGED <<state, polls, gopPreserved, ringsClean, hwBound, submittedFence>>

InitFail ==
    /\ state = "Init"
    /\ state' = "Error"
    /\ ringsClean' = TRUE
    /\ UNCHANGED <<polls, gopPreserved, hwBound, submittedFence, completedFence>>

StartReset ==
    /\ state = "Ready"
    /\ state' = "Resetting"
    /\ polls' = 0
    /\ ringsClean' = FALSE
    /\ UNCHANGED <<gopPreserved, hwBound, submittedFence, completedFence>>

PollReset ==
    /\ state = "Resetting"
    /\ polls < MaxPolls
    /\ polls' = polls + 1
    /\ UNCHANGED <<state, gopPreserved, ringsClean, hwBound, submittedFence, completedFence>>

ResetComplete ==
    /\ state = "Resetting"
    /\ state' = "Ready"
    /\ polls' = 0
    /\ ringsClean' = TRUE
    /\ hwBound' = FALSE
    /\ submittedFence' = 0
    /\ completedFence' = 0
    /\ UNCHANGED gopPreserved

ResetTimeout ==
    /\ state = "Resetting"
    /\ polls = MaxPolls
    /\ state' = "Error"
    /\ ringsClean' = FALSE
    /\ UNCHANGED <<polls, gopPreserved, hwBound, submittedFence, completedFence>>

Stutter == UNCHANGED vars

Next ==
    \/ BeginInit
    \/ FinishInit
    \/ BindHwQueue
    \/ SubmitDispatch
    \/ RetireFence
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
    /\ hwBound \in BOOLEAN
    /\ submittedFence \in 0..4
    /\ completedFence \in 0..4

PollsBoundedInv ==
    polls <= MaxPolls

ReadyRequiresCleanRingsInv ==
    (state = "Ready") => (gopPreserved = TRUE /\ ringsClean = TRUE)

ResettingNotCleanInv ==
    (state = "Resetting") => (ringsClean = FALSE /\ polls <= MaxPolls)

FenceMonotonicInv ==
    /\ completedFence <= submittedFence
    /\ (submittedFence > 0) => (hwBound = TRUE)

=============================================================================
