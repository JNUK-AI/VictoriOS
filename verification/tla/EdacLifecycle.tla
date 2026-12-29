---------------------------- MODULE EdacLifecycle ----------------------------
EXTENDS Integers, FiniteSets

CONSTANTS Cpus, Frames, MaxStepPages

VARIABLES
    pageState,      \* {"sealed", "unsealed", "migrating"}
    pageFrame,      \* current physical frame backing the tracked page
    frameState,     \* [Frames -> {"free", "active", "quarantined"}]
    stepCount,      \* [Cpus -> 0..MaxStepPages]
    lockHeld,       \* [Cpus -> 0..6] (0=none, 2=L2_vm, 3=L2b_tlb, 5=L5_edac, 6=L6_pmm)
    scrubPending,   \* BOOLEAN: background scrub detected CE >= threshold
    dataHealthy     \* BOOLEAN: logical data matches ECC invariant

vars == <<pageState, pageFrame, frameState, stepCount, lockHeld, scrubPending, dataHealthy>>

Init ==
    /\ pageState = "sealed"
    /\ pageFrame = CHOOSE f \in Frames : TRUE
    /\ frameState = [f \in Frames |-> IF f = CHOOSE x \in Frames : TRUE THEN "active" ELSE "free"]
    /\ stepCount = [c \in Cpus |-> 0]
    /\ lockHeld = [c \in Cpus |-> 0]
    /\ scrubPending = FALSE
    /\ dataHealthy = TRUE

\* Strict-trap or cold-seal page fault unseals a healthy page and starts step window.
PageFaultUnseal(c) ==
    /\ pageState = "sealed"
    /\ stepCount[c] = 0
    /\ lockHeld[c] = 0
    /\ pageState' = "unsealed"
    /\ stepCount' = [stepCount EXCEPT ![c] = 1]
    /\ lockHeld' = [lockHeld EXCEPT ![c] = 5]
    /\ UNCHANGED <<pageFrame, frameState, scrubPending, dataHealthy>>

\* Single-step #DB trap finishes instruction, re-encodes ECC, and re-seals page.
DebugStepReseal(c) ==
    /\ pageState = "unsealed"
    /\ stepCount[c] > 0
    /\ lockHeld[c] = 5
    /\ pageState' = "sealed"
    /\ stepCount' = [stepCount EXCEPT ![c] = 0]
    /\ lockHeld' = [lockHeld EXCEPT ![c] = 0]
    /\ dataHealthy' = TRUE
    /\ UNCHANGED <<pageFrame, frameState, scrubPending>>

\* Background scrub flags migration when a correctable error crosses threshold.
ScrubFlagMigration ==
    /\ pageState = "sealed"
    /\ ~scrubPending
    /\ scrubPending' = TRUE
    /\ UNCHANGED <<pageState, pageFrame, frameState, stepCount, lockHeld, dataHealthy>>

\* Live frame migration under ascending lock order L2 -> L2b -> L5 -> L6.
BeginMigration(c) ==
    /\ scrubPending
    /\ pageState = "sealed"
    /\ lockHeld[c] = 0
    /\ \E nf \in Frames : frameState[nf] = "free"
    /\ pageState' = "migrating"
    /\ lockHeld' = [lockHeld EXCEPT ![c] = 2]
    /\ UNCHANGED <<pageFrame, frameState, stepCount, scrubPending, dataHealthy>>

FinishMigration(c, nf) ==
    /\ pageState = "migrating"
    /\ lockHeld[c] = 2
    /\ frameState[nf] = "free"
    /\ LET old == pageFrame IN
       /\ pageFrame' = nf
       /\ frameState' = [frameState EXCEPT ![old] = "quarantined", ![nf] = "active"]
       /\ pageState' = "sealed"
       /\ lockHeld' = [lockHeld EXCEPT ![c] = 0]
       /\ scrubPending' = FALSE
       /\ UNCHANGED <<stepCount, dataHealthy>>

\* Quarantined frames may never become free or active again.
Next ==
    \/ \E c \in Cpus : PageFaultUnseal(c)
    \/ \E c \in Cpus : DebugStepReseal(c)
    \/ ScrubFlagMigration
    \/ \E c \in Cpus : BeginMigration(c)
    \/ \E c \in Cpus, nf \in Frames : FinishMigration(c, nf)
    \/ UNCHANGED vars

Spec == Init /\ [][Next]_vars

TypeInvariant ==
    /\ pageState \in {"sealed", "unsealed", "migrating"}
    /\ pageFrame \in Frames
    /\ \A f \in Frames : frameState[f] \in {"free", "active", "quarantined"}
    /\ \A c \in Cpus : stepCount[c] \in 0..MaxStepPages
    /\ \A c \in Cpus : lockHeld[c] \in {0, 2, 3, 5, 6}
    /\ scrubPending \in BOOLEAN
    /\ dataHealthy \in BOOLEAN

ActiveFrameNotQuarantined ==
    frameState[pageFrame] = "active"

StrictTrapWindowBounded ==
    \A c \in Cpus : stepCount[c] <= MaxStepPages

QuarantinePermanentInvariant ==
    [][\A f \in Frames : frameState[f] = "quarantined" => frameState'[f] = "quarantined"]_vars

=============================================================================
