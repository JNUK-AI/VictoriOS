------------------------ MODULE CommandStack2D ------------------------
EXTENDS Naturals

VARIABLES depth, commands, dirtyTiles, skippedClean

vars == <<depth, commands, dirtyTiles, skippedClean>>

Init ==
    /\ depth = 0
    /\ commands = 0
    /\ dirtyTiles = 0
    /\ skippedClean = TRUE

PushState ==
    /\ depth < 32
    /\ depth' = depth + 1
    /\ UNCHANGED <<commands, dirtyTiles, skippedClean>>

PopState ==
    /\ depth > 0
    /\ depth' = depth - 1
    /\ UNCHANGED <<commands, dirtyTiles, skippedClean>>

RecordCommand ==
    /\ commands < 64
    /\ commands' = commands + 1
    /\ UNCHANGED <<depth, dirtyTiles, skippedClean>>

MarkTileDirty ==
    /\ dirtyTiles < 4
    /\ dirtyTiles' = dirtyTiles + 1
    /\ skippedClean' = FALSE
    /\ UNCHANGED <<depth, commands>>

ResetFrame ==
    /\ depth = 0
    /\ commands' = 0
    /\ dirtyTiles' = 0
    /\ skippedClean' = TRUE
    /\ UNCHANGED <<depth>>

Next ==
    \/ PushState
    \/ PopState
    \/ RecordCommand
    \/ MarkTileDirty
    \/ ResetFrame

Spec == Init /\ [][Next]_vars

TypeOK ==
    /\ depth \in 0..32
    /\ commands \in 0..64
    /\ dirtyTiles \in 0..4
    /\ skippedClean \in BOOLEAN

CleanFrameSkipsWork ==
    (dirtyTiles = 0) => skippedClean
======================================================================
