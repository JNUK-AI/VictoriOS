-------------------------------- MODULE I801 --------------------------------
(*
 * Formal state-machine model for userspace/drivers/smbus/intel/i801.
 * Models initialisation, INUSE_STS semaphore mutual exclusion across clients,
 * bounded polling, KILL abort recovery, and E32B auxiliary control cleanup.
 *)
EXTENDS Naturals, TLC

CONSTANT MaxPolls, Clients

States == {"Uninitialized", "Idle", "Busy", "Killing", "Done", "Faulted"}

VARIABLES
    state,
    owner,
    polls,
    e32b,
    initialized

vars == <<state, owner, polls, e32b, initialized>>

Init ==
    /\ state = "Uninitialized"
    /\ owner = 0
    /\ polls = 0
    /\ e32b = FALSE
    /\ initialized = FALSE

InitializeOk ==
    /\ state = "Uninitialized"
    /\ state' = "Idle"
    /\ initialized' = TRUE
    /\ UNCHANGED <<owner, polls, e32b>>

InitializeFail ==
    /\ state = "Uninitialized"
    /\ state' = "Faulted"
    /\ UNCHANGED <<owner, polls, e32b, initialized>>

AcquireSemaphore(c) ==
    /\ c \in Clients
    /\ state = "Idle"
    /\ owner = 0
    /\ owner' = c
    /\ UNCHANGED <<state, polls, e32b, initialized>>

ReleaseSemaphore(c) ==
    /\ c \in Clients
    /\ state = "Idle"
    /\ owner = c
    /\ owner' = 0
    /\ UNCHANGED <<state, polls, e32b, initialized>>

StartTransfer(c, useBlock) ==
    /\ c \in Clients
    /\ state = "Idle"
    /\ owner = c
    /\ useBlock \in BOOLEAN
    /\ state' = "Busy"
    /\ polls' = 0
    /\ e32b' = useBlock
    /\ UNCHANGED <<owner, initialized>>

PollBusy ==
    /\ state = "Busy"
    /\ polls < MaxPolls
    /\ polls' = polls + 1
    /\ UNCHANGED <<state, owner, e32b, initialized>>

CompleteTransfer ==
    /\ state = "Busy"
    /\ state' = "Done"
    /\ e32b' = FALSE
    /\ UNCHANGED <<owner, polls, initialized>>

TriggerKill ==
    /\ state = "Busy"
    /\ polls = MaxPolls
    /\ state' = "Killing"
    /\ UNCHANGED <<owner, polls, e32b, initialized>>

FinishKill ==
    /\ state = "Killing"
    /\ state' = "Done"
    /\ e32b' = FALSE
    /\ UNCHANGED <<owner, polls, initialized>>

AckDone ==
    /\ state = "Done"
    /\ state' = "Idle"
    /\ polls' = 0
    /\ UNCHANGED <<owner, e32b, initialized>>

Stutter == UNCHANGED vars

Next ==
    \/ InitializeOk
    \/ InitializeFail
    \/ \E c \in Clients : AcquireSemaphore(c)
    \/ \E c \in Clients : ReleaseSemaphore(c)
    \/ \E c \in Clients : \E b \in BOOLEAN : StartTransfer(c, b)
    \/ PollBusy
    \/ CompleteTransfer
    \/ TriggerKill
    \/ FinishKill
    \/ AckDone
    \/ Stutter

Spec ==
    Init /\ [][Next]_vars

(* -------------------- Safety Invariants -------------------- *)

TypeOK ==
    /\ state \in States
    /\ owner \in ({0} \cup Clients)
    /\ polls \in 0..MaxPolls
    /\ e32b \in BOOLEAN
    /\ initialized \in BOOLEAN

SemaphoreMutexInv ==
    state \in {"Busy", "Killing"} => owner \in Clients

PollsBoundedInv ==
    polls <= MaxPolls

IdleCleanAuxInv ==
    state \in {"Uninitialized", "Idle", "Done", "Faulted"} => e32b = FALSE

ActiveImpliesInitInv ==
    state \in {"Busy", "Killing", "Done"} => initialized = TRUE

=============================================================================
