--------------------------- MODULE SpinLockOrder ----------------------------
EXTENDS Naturals, FiniteSets

(*
 * Refinement mapping to production C++ (include/victorios/smp/SpinLock.hpp):
 *   State owners[l]  -> set of CPUs holding SpinLock<Level>
 *   State waiting[c] -> CPU c spinning inside SpinLock<Level>::lock()
 *   CanRequest(c, l) -> canAcquireLockLevel(heldMask, l)
 *)

CONSTANTS NumCpus, MaxLevel

Cpus == 1..NumCpus
Levels == 1..MaxLevel

VARIABLES owners, waiting

vars == <<owners, waiting>>

TypeOK ==
    /\ owners \in [Levels -> SUBSET Cpus]
    /\ waiting \in [Cpus -> 0..MaxLevel]

HeldLevels(c) == {l \in Levels : c \in owners[l]}

CanRequest(c, l) ==
    /\ waiting[c] = 0
    /\ \A h \in HeldLevels(c) : h < l

RequestOrAcquire(c, l) ==
    /\ CanRequest(c, l)
    /\ IF owners[l] = {}
       THEN /\ owners' = [owners EXCEPT ![l] = {c}]
            /\ UNCHANGED waiting
       ELSE /\ waiting' = [waiting EXCEPT ![c] = l]
            /\ UNCHANGED owners

CompleteWait(c) ==
    /\ waiting[c] /= 0
    /\ owners[waiting[c]] = {}
    /\ owners' = [owners EXCEPT ![waiting[c]] = {c}]
    /\ waiting' = [waiting EXCEPT ![c] = 0]

ReleaseSpecific(c, l) ==
    /\ waiting[c] = 0
    /\ c \in owners[l]
    /\ \A h \in HeldLevels(c) : h <= l
    /\ owners' = [owners EXCEPT ![l] = owners[l] \ {c}]
    /\ UNCHANGED waiting

ReleaseHighest(c) ==
    \E l \in HeldLevels(c) : ReleaseSpecific(c, l)

Init ==
    /\ owners = [l \in Levels |-> {}]
    /\ waiting = [c \in Cpus |-> 0]

Next ==
    \/ \E c \in Cpus, l \in Levels : RequestOrAcquire(c, l)
    \/ \E c \in Cpus : CompleteWait(c)
    \/ \E c \in Cpus : ReleaseHighest(c)

Spec ==
    /\ Init
    /\ [][Next]_vars
    /\ \A c \in Cpus, l \in Levels : SF_vars(ReleaseSpecific(c, l))
    /\ \A c \in Cpus : SF_vars(CompleteWait(c))

MutualExclusion ==
    \A l \in Levels : Cardinality(owners[l]) <= 1

StrictHierarchyHeld ==
    \A c \in Cpus :
        waiting[c] /= 0 => (\A h \in HeldLevels(c) : h < waiting[c])

WaitsFor(c1, c2) ==
    /\ waiting[c1] /= 0
    /\ c2 \in owners[waiting[c1]]

RECURSIVE Reachable(_, _, _)
Reachable(src, dst, seen) ==
    \/ WaitsFor(src, dst)
    \/ \E mid \in Cpus \ seen :
        WaitsFor(src, mid) /\ Reachable(mid, dst, seen \cup {mid})

NoDeadlockCycle ==
    ~ \E c \in Cpus : Reachable(c, c, {c})

NoPermanentWait ==
    \A c \in Cpus : [](waiting[c] /= 0 => <>(waiting[c] = 0))

=============================================================================
