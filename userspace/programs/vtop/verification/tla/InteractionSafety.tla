---------------------- MODULE InteractionSafety ----------------------
EXTENDS Naturals

CONSTANTS SelfPid, ProtectedMaxPid, TargetPids

VARIABLES mode, confirmPending, pendingPid, confirmed, lastSignalledPid

vars == <<mode, confirmPending, pendingPid, confirmed, lastSignalledPid>>

Modes == {"ReadOnly", "Interactive"}

Init ==
    /\ mode = "ReadOnly"
    /\ confirmPending = FALSE
    /\ pendingPid = 0
    /\ confirmed = FALSE
    /\ lastSignalledPid = 0

EnterInteractive ==
    /\ mode = "ReadOnly"
    /\ mode' = "Interactive"
    /\ UNCHANGED <<confirmPending, pendingPid, confirmed, lastSignalledPid>>

ReturnReadOnly ==
    /\ mode = "Interactive"
    /\ mode' = "ReadOnly"
    /\ confirmPending' = FALSE
    /\ pendingPid' = 0
    /\ confirmed' = FALSE
    /\ UNCHANGED <<lastSignalledPid>>

RequestSignal(pid) ==
    /\ mode = "Interactive"
    /\ ~confirmPending
    /\ pid \in TargetPids
    /\ pid > ProtectedMaxPid
    /\ pid # SelfPid
    /\ confirmPending' = TRUE
    /\ pendingPid' = pid
    /\ confirmed' = FALSE
    /\ UNCHANGED <<mode, lastSignalledPid>>

CancelSignal ==
    /\ confirmPending
    /\ confirmPending' = FALSE
    /\ pendingPid' = 0
    /\ confirmed' = FALSE
    /\ UNCHANGED <<mode, lastSignalledPid>>

ConfirmAndDispatch ==
    /\ mode = "Interactive"
    /\ confirmPending
    /\ pendingPid > ProtectedMaxPid
    /\ pendingPid # SelfPid
    /\ confirmed' = TRUE
    /\ lastSignalledPid' = pendingPid
    /\ confirmPending' = FALSE
    /\ pendingPid' = 0
    /\ UNCHANGED <<mode>>

Next ==
    \/ EnterInteractive
    \/ ReturnReadOnly
    \/ (\E p \in TargetPids : RequestSignal(p))
    \/ CancelSignal
    \/ ConfirmAndDispatch

Spec == Init /\ [][Next]_vars

TypeOk ==
    /\ mode \in Modes
    /\ confirmPending \in BOOLEAN
    /\ confirmed \in BOOLEAN

NoPendingConfirmInReadOnly ==
    (mode = "ReadOnly") => (~confirmPending /\ ~confirmed)

ProtectedPidNeverSignalled ==
    (lastSignalledPid = 0) \/ (lastSignalledPid > ProtectedMaxPid /\ lastSignalledPid # SelfPid)

NoSignalWithoutExplicitConfirm ==
    (lastSignalledPid # 0 /\ mode = "Interactive" /\ ~confirmPending) => (lastSignalledPid > ProtectedMaxPid)
======================================================================
