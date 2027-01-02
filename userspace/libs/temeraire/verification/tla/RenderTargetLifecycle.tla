------------------- MODULE RenderTargetLifecycle -------------------
EXTENDS Naturals

VARIABLES bound, samples, width, height, dirtyCount

vars == <<bound, samples, width, height, dirtyCount>>

AllowedSamples == {1, 2, 4, 8}

Init ==
    /\ bound = FALSE
    /\ samples = 1
    /\ width = 0
    /\ height = 0
    /\ dirtyCount = 0

BindValid ==
    /\ bound = FALSE
    /\ bound' = TRUE
    /\ samples' \in AllowedSamples
    /\ width' = 1920
    /\ height' = 1080
    /\ dirtyCount' = 0

ChangeSamples ==
    /\ bound = TRUE
    /\ samples' \in AllowedSamples
    /\ UNCHANGED <<bound, width, height, dirtyCount>>

MarkDirty ==
    /\ bound = TRUE
    /\ dirtyCount < 32
    /\ dirtyCount' = dirtyCount + 1
    /\ UNCHANGED <<bound, samples, width, height>>

ClearDirty ==
    /\ bound = TRUE
    /\ dirtyCount' = 0
    /\ UNCHANGED <<bound, samples, width, height>>

Unbind ==
    /\ bound = TRUE
    /\ bound' = FALSE
    /\ width' = 0
    /\ height' = 0
    /\ dirtyCount' = 0
    /\ UNCHANGED <<samples>>

Next ==
    \/ BindValid
    \/ ChangeSamples
    \/ MarkDirty
    \/ ClearDirty
    \/ Unbind

Spec == Init /\ [][Next]_vars

TypeOK ==
    /\ bound \in BOOLEAN
    /\ samples \in AllowedSamples
    /\ width \in {0, 1920}
    /\ height \in {0, 1080}
    /\ dirtyCount \in 0..32

BoundMatchesDimensions ==
    bound <=> (width > 0 /\ height > 0)

UnboundAlwaysClean ==
    (~bound) => (dirtyCount = 0)
====================================================================
