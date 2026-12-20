--------------------------- MODULE SpinLockOrder ----------------------------
EXTENDS Naturals, FiniteSets

CONSTANTS NumCpus, MaxLevel

Cpus == 1..NumCpus
Levels == 1..MaxLevel

VARIABLES owner

vars == <<owner>>

TypeOK ==
    /\ owner \in [Levels -> 0..NumCpus]

HeldLevels(c) == {l \in Levels : owner[l] = c}

CanAcquire(c, l) ==
    /\ owner[l] = 0
    /\ \A h \in HeldLevels(c) : h < l

Acquire(c, l) ==
    /\ CanAcquire(c, l)
    /\ owner' = [owner EXCEPT ![l] = c]

Release(c, l) ==
    /\ owner[l] = c
    /\ \A h \in HeldLevels(c) : h <= l
    /\ owner' = [owner EXCEPT ![l] = 0]

Init ==
    /\ owner = [l \in Levels |-> 0]

Next ==
    \E c \in Cpus, l \in Levels : Acquire(c, l) \/ Release(c, l)

Spec == Init /\ [][Next]_vars

MutualExclusion ==
    \A l \in Levels, c1 \in Cpus, c2 \in Cpus :
        (owner[l] = c1 /\ owner[l] = c2) => c1 = c2

OrderPreserved ==
    \A c \in Cpus, l1 \in Levels, l2 \in Levels :
        (owner[l1] = c /\ owner[l2] = c /\ l1 /= l2) => (l1 < l2 \/ l2 < l1)

=============================================================================
