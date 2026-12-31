------------------------------ MODULE Gk107gl ------------------------------
(*
 * Formal state-machine model for userspace/drivers/gpu/nvidia/gk107gl.
 * Models PCI init, GOP preservation, GPFIFO channel readiness, PMC reset, and errors.
 *)
EXTENDS Naturals, TLC

CONSTANT MaxPolls

States == {"Uninitialized", "Init", "Ready", "Resetting", "Error"}

VARIABLES
    state,
    polls,
    gopPreserved,
    channelClean,
    raminBound,
    runlistCommitted,
    hwBound,
    submittedFence,
    completedFence

vars == <<state, polls, gopPreserved, channelClean, raminBound, runlistCommitted, hwBound, submittedFence, completedFence>>

Init ==
    /\ state = "Uninitialized"
    /\ polls = 0
    /\ gopPreserved = TRUE
    /\ channelClean = TRUE
    /\ raminBound = FALSE
    /\ runlistCommitted = FALSE
    /\ hwBound = FALSE
    /\ submittedFence = 0
    /\ completedFence = 0

BeginInit ==
    /\ state = "Uninitialized"
    /\ state' = "Init"
    /\ polls' = 0
    /\ gopPreserved' = TRUE
    /\ channelClean' = TRUE
    /\ raminBound' = FALSE
    /\ runlistCommitted' = FALSE
    /\ hwBound' = FALSE
    /\ submittedFence' = 0
    /\ completedFence' = 0

FinishInit ==
    /\ state = "Init"
    /\ gopPreserved = TRUE
    /\ state' = "Ready"
    /\ channelClean' = TRUE
    /\ UNCHANGED <<polls, gopPreserved, raminBound, runlistCommitted, hwBound, submittedFence, completedFence>>

SetupRaminPde ==
    /\ state = "Ready"
    /\ raminBound = FALSE
    /\ raminBound' = TRUE
    /\ UNCHANGED <<state, polls, gopPreserved, channelClean, runlistCommitted, hwBound, submittedFence, completedFence>>

CommitRunlist ==
    /\ state = "Ready"
    /\ raminBound = TRUE
    /\ runlistCommitted = FALSE
    /\ runlistCommitted' = TRUE
    /\ UNCHANGED <<state, polls, gopPreserved, channelClean, raminBound, hwBound, submittedFence, completedFence>>

BindHwChannel ==
    /\ state = "Ready"
    /\ raminBound = TRUE
    /\ runlistCommitted = TRUE
    /\ hwBound = FALSE
    /\ hwBound' = TRUE
    /\ UNCHANGED <<state, polls, gopPreserved, channelClean, raminBound, runlistCommitted, submittedFence, completedFence>>

SubmitDispatch ==
    /\ state = "Ready"
    /\ raminBound = TRUE
    /\ runlistCommitted = TRUE
    /\ hwBound = TRUE
    /\ submittedFence < 4
    /\ submittedFence' = submittedFence + 1
    /\ UNCHANGED <<state, polls, gopPreserved, channelClean, raminBound, runlistCommitted, hwBound, completedFence>>

RetireFence ==
    /\ state = "Ready"
    /\ hwBound = TRUE
    /\ completedFence < submittedFence
    /\ completedFence' = completedFence + 1
    /\ UNCHANGED <<state, polls, gopPreserved, channelClean, raminBound, runlistCommitted, hwBound, submittedFence>>

InitFail ==
    /\ state = "Init"
    /\ state' = "Error"
    /\ channelClean' = TRUE
    /\ UNCHANGED <<polls, gopPreserved, raminBound, runlistCommitted, hwBound, submittedFence, completedFence>>

StartReset ==
    /\ state = "Ready"
    /\ state' = "Resetting"
    /\ polls' = 0
    /\ channelClean' = FALSE
    /\ UNCHANGED <<gopPreserved, raminBound, runlistCommitted, hwBound, submittedFence, completedFence>>

PollReset ==
    /\ state = "Resetting"
    /\ polls < MaxPolls
    /\ polls' = polls + 1
    /\ UNCHANGED <<state, gopPreserved, channelClean, raminBound, runlistCommitted, hwBound, submittedFence, completedFence>>

ResetComplete ==
    /\ state = "Resetting"
    /\ state' = "Ready"
    /\ polls' = 0
    /\ channelClean' = TRUE
    /\ raminBound' = FALSE
    /\ runlistCommitted' = FALSE
    /\ hwBound' = FALSE
    /\ submittedFence' = 0
    /\ completedFence' = 0
    /\ UNCHANGED gopPreserved

ResetTimeout ==
    /\ state = "Resetting"
    /\ polls = MaxPolls
    /\ state' = "Error"
    /\ channelClean' = FALSE
    /\ UNCHANGED <<polls, gopPreserved, raminBound, runlistCommitted, hwBound, submittedFence, completedFence>>

Stutter == UNCHANGED vars

Next ==
    \/ BeginInit
    \/ FinishInit
    \/ SetupRaminPde
    \/ CommitRunlist
    \/ BindHwChannel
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
    /\ channelClean \in BOOLEAN
    /\ raminBound \in BOOLEAN
    /\ runlistCommitted \in BOOLEAN
    /\ hwBound \in BOOLEAN
    /\ submittedFence \in 0..4
    /\ completedFence \in 0..4

PollsBoundedInv ==
    polls <= MaxPolls

ReadyRequiresCleanChannelInv ==
    (state = "Ready") => (gopPreserved = TRUE /\ channelClean = TRUE)

ResettingNotCleanInv ==
    (state = "Resetting") => (channelClean = FALSE /\ polls <= MaxPolls)

FenceMonotonicInv ==
    /\ completedFence <= submittedFence
    /\ (submittedFence > 0) => (hwBound = TRUE)

FifoCommitBeforeSubmitInv ==
    (submittedFence > 0) => (raminBound = TRUE /\ runlistCommitted = TRUE /\ hwBound = TRUE)

=============================================================================
