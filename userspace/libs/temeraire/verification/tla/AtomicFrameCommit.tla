---------------------- MODULE AtomicFrameCommit ----------------------
EXTENDS Naturals

VARIABLES state, segmentCount, damageCount, sequence

vars == <<state, segmentCount, damageCount, sequence>>

States == {"Idle", "Staging", "Committed"}

Init ==
    /\ state = "Idle"
    /\ segmentCount = 0
    /\ damageCount = 0
    /\ sequence = 0

StageValid ==
    /\ state = "Idle"
    /\ sequence < 4
    /\ segmentCount' \in 1..16
    /\ damageCount' \in 0..32
    /\ state' = "Staging"
    /\ UNCHANGED <<sequence>>

ResetEpoch ==
    /\ state = "Idle"
    /\ sequence = 4
    /\ sequence' = 0
    /\ UNCHANGED <<state, segmentCount, damageCount>>

PublishCommit ==
    /\ state = "Staging"
    /\ sequence < 4
    /\ state' = "Committed"
    /\ sequence' = sequence + 1
    /\ UNCHANGED <<segmentCount, damageCount>>

RetireCommit ==
    /\ state = "Committed"
    /\ state' = "Idle"
    /\ segmentCount' = 0
    /\ damageCount' = 0
    /\ UNCHANGED <<sequence>>

Next ==
    \/ StageValid
    \/ ResetEpoch
    \/ PublishCommit
    \/ RetireCommit

Spec == Init /\ [][Next]_vars

TypeOK ==
    /\ state \in States
    /\ segmentCount \in 0..16
    /\ damageCount \in 0..32
    /\ sequence \in 0..4

ActiveCommitHasSegments ==
    (state \in {"Staging", "Committed"}) => (segmentCount >= 1 /\ segmentCount <= 16)

IdleHasNoSegments ==
    (state = "Idle") => (segmentCount = 0 /\ damageCount = 0)
======================================================================
