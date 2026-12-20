-------------------------- MODULE TlbShootdownTso ---------------------------
EXTENDS Naturals, FiniteSets

CONSTANTS NumTargets

Targets == 1..NumTargets

VARIABLES pteCleared, pending, staleTlb, frameReclaimed

vars == <<pteCleared, pending, staleTlb, frameReclaimed>>

TypeOK ==
    /\ pteCleared \in BOOLEAN
    /\ pending \subseteq Targets
    /\ staleTlb \in [Targets -> BOOLEAN]
    /\ frameReclaimed \in BOOLEAN

Init ==
    /\ pteCleared = FALSE
    /\ pending = {}
    /\ staleTlb = [c \in Targets |-> TRUE]
    /\ frameReclaimed = FALSE

ClearPteAndSendIpi ==
    /\ ~pteCleared
    /\ ~frameReclaimed
    /\ pteCleared' = TRUE
    /\ pending' = Targets
    /\ UNCHANGED <<staleTlb, frameReclaimed>>

TargetFlushAndAck(c) ==
    /\ pteCleared
    /\ c \in pending
    /\ staleTlb' = [staleTlb EXCEPT ![c] = FALSE]
    /\ pending' = pending \ {c}
    /\ UNCHANGED <<pteCleared, frameReclaimed>>

ReclaimFrame ==
    /\ pteCleared
    /\ pending = {}
    /\ ~frameReclaimed
    /\ frameReclaimed' = TRUE
    /\ UNCHANGED <<pteCleared, pending, staleTlb>>

Done ==
    /\ frameReclaimed
    /\ UNCHANGED vars

Next ==
    \/ ClearPteAndSendIpi
    \/ \E c \in Targets : TargetFlushAndAck(c)
    \/ ReclaimFrame
    \/ Done

Spec == Init /\ [][Next]_vars

NoStaleTlbAfterReclaim ==
    frameReclaimed => \A c \in Targets : ~staleTlb[c]

=============================================================================
