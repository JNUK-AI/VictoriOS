---------------------------- MODULE FutexLiveness -----------------------------
EXTENDS Naturals

VARIABLES word, waiterState

vars == <<word, waiterState>>

TypeOK ==
    /\ word \in {0, 1}
    /\ waiterState \in {"Running", "Blocked"}

Init ==
    /\ word = 0
    /\ waiterState = "Running"

WaitIfZero ==
    /\ waiterState = "Running"
    /\ word = 0
    /\ waiterState' = "Blocked"
    /\ UNCHANGED word

StoreOneAndWake ==
    /\ word = 0
    /\ word' = 1
    /\ waiterState' = "Running"

Reset ==
    /\ word = 1
    /\ waiterState = "Running"
    /\ word' = 0
    /\ UNCHANGED waiterState

Next ==
    \/ WaitIfZero
    \/ StoreOneAndWake
    \/ Reset

Spec == Init /\ [][Next]_vars

NoLostWakeup ==
    waiterState = "Blocked" => word = 0

=============================================================================
