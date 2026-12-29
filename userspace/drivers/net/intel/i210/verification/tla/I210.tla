-------------------------------- MODULE I210 --------------------------------
(*
 * Formal state-machine model for userspace/drivers/net/intel/i210.
 * Models bounded reset, MAC validation, ring enablement, and IRQ masking.
 *)
EXTENDS Naturals, TLC

CONSTANT MaxPolls

States == {"Uninitialized", "Resetting", "Ready", "Error"}

VARIABLES
    state,
    polls,
    macValid,
    irqEnabled

vars == <<state, polls, macValid, irqEnabled>>

Init ==
    /\ state = "Uninitialized"
    /\ polls = 0
    /\ macValid = FALSE
    /\ irqEnabled = FALSE

StartReset ==
    /\ state = "Uninitialized"
    /\ state' = "Resetting"
    /\ polls' = 0
    /\ UNCHANGED <<macValid, irqEnabled>>

PollReset ==
    /\ state = "Resetting"
    /\ polls < MaxPolls
    /\ polls' = polls + 1
    /\ UNCHANGED <<state, macValid, irqEnabled>>

ResetTimeout ==
    /\ state = "Resetting"
    /\ polls = MaxPolls
    /\ state' = "Error"
    /\ irqEnabled' = FALSE
    /\ UNCHANGED <<polls, macValid>>

FinishInit ==
    /\ state = "Resetting"
    /\ state' = "Ready"
    /\ macValid' = TRUE
    /\ UNCHANGED <<polls, irqEnabled>>

FailMac ==
    /\ state = "Resetting"
    /\ state' = "Error"
    /\ macValid' = FALSE
    /\ irqEnabled' = FALSE
    /\ UNCHANGED polls

ToggleIrq(flag) ==
    /\ state = "Ready"
    /\ flag \in BOOLEAN
    /\ irqEnabled' = flag
    /\ UNCHANGED <<state, polls, macValid>>

Stutter == UNCHANGED vars

Next ==
    \/ StartReset
    \/ PollReset
    \/ ResetTimeout
    \/ FinishInit
    \/ FailMac
    \/ \E f \in BOOLEAN : ToggleIrq(f)
    \/ Stutter

Spec ==
    Init /\ [][Next]_vars

TypeOK ==
    /\ state \in States
    /\ polls \in 0..MaxPolls
    /\ macValid \in BOOLEAN
    /\ irqEnabled \in BOOLEAN

PollsBoundedInv ==
    polls <= MaxPolls

ReadyRequiresValidMacInv ==
    (state = "Ready") => (macValid = TRUE)

ErrorMaskedInv ==
    (state = "Error") => (irqEnabled = FALSE)

=============================================================================
