------------------------------ MODULE C610Ahci ------------------------------
(*
 * Formal state-machine model for userspace/drivers/storage/intel/c610_ahci.
 * Models BIOS/OS ownership handoff, bounded polling, DMA validation,
 * rollback zeroization on init failure, and safe interrupt acknowledgement.
 *)
EXTENDS Naturals, TLC

CONSTANT MaxPolls

States == {"Uninitialized", "Handoff", "Ready", "Error"}

VARIABLES
    state,
    bos,
    polls,
    dmaZeroed,
    irqEnabled

vars == <<state, bos, polls, dmaZeroed, irqEnabled>>

Init ==
    /\ state = "Uninitialized"
    /\ bos = TRUE
    /\ polls = 0
    /\ dmaZeroed = TRUE
    /\ irqEnabled = FALSE

StartHandoff ==
    /\ state = "Uninitialized"
    /\ state' = "Handoff"
    /\ polls' = 0
    /\ UNCHANGED <<bos, dmaZeroed, irqEnabled>>

PollHandoff ==
    /\ state = "Handoff"
    /\ bos = TRUE
    /\ polls < MaxPolls
    /\ polls' = polls + 1
    /\ UNCHANGED <<state, bos, dmaZeroed, irqEnabled>>

BiosRelease ==
    /\ state = "Handoff"
    /\ bos = TRUE
    /\ bos' = FALSE
    /\ UNCHANGED <<state, polls, dmaZeroed, irqEnabled>>

EnterReady ==
    /\ state = "Handoff"
    /\ bos = FALSE
    /\ state' = "Ready"
    /\ dmaZeroed' = FALSE
    /\ UNCHANGED <<bos, polls, irqEnabled>>

HandoffTimeout ==
    /\ state = "Handoff"
    /\ bos = TRUE
    /\ polls = MaxPolls
    /\ state' = "Error"
    /\ dmaZeroed' = TRUE
    /\ irqEnabled' = FALSE
    /\ UNCHANGED <<bos, polls>>

InitRollback ==
    /\ state = "Ready"
    /\ state' = "Error"
    /\ dmaZeroed' = TRUE
    /\ irqEnabled' = FALSE
    /\ UNCHANGED <<bos, polls>>

ToggleIrq(flag) ==
    /\ state = "Ready"
    /\ flag \in BOOLEAN
    /\ irqEnabled' = flag
    /\ UNCHANGED <<state, bos, polls, dmaZeroed>>

Stutter == UNCHANGED vars

Next ==
    \/ StartHandoff
    \/ PollHandoff
    \/ BiosRelease
    \/ EnterReady
    \/ HandoffTimeout
    \/ InitRollback
    \/ \E f \in BOOLEAN : ToggleIrq(f)
    \/ Stutter

Spec ==
    Init /\ [][Next]_vars

TypeOK ==
    /\ state \in States
    /\ bos \in BOOLEAN
    /\ polls \in 0..MaxPolls
    /\ dmaZeroed \in BOOLEAN
    /\ irqEnabled \in BOOLEAN

PollsBoundedInv ==
    polls <= MaxPolls

ReadyRequiresOsOwnerInv ==
    (state = "Ready") => (bos = FALSE)

ErrorZeroedAndMaskedInv ==
    (state = "Error") => (dmaZeroed = TRUE /\ irqEnabled = FALSE)

=============================================================================
