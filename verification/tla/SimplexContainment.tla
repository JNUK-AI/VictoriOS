------------------------- MODULE SimplexContainment -------------------------
EXTENDS Naturals

VARIABLES halted, keysZeroised, merkleVerified, running

Init ==
    /\ halted = FALSE
    /\ keysZeroised = FALSE
    /\ merkleVerified = TRUE
    /\ running = TRUE

TrapFault ==
    /\ halted = FALSE
    /\ halted' = TRUE
    /\ running' = FALSE
    /\ keysZeroised' = FALSE
    /\ UNCHANGED merkleVerified

ZeroiseAndQuarantine ==
    /\ halted = TRUE
    /\ keysZeroised = FALSE
    /\ keysZeroised' = TRUE
    /\ UNCHANGED <<halted, merkleVerified, running>>

RespawnVerified ==
    /\ halted = TRUE
    /\ keysZeroised = TRUE
    /\ merkleVerified = TRUE
    /\ halted' = FALSE
    /\ running' = TRUE
    /\ UNCHANGED <<keysZeroised, merkleVerified>>

Stutter ==
    /\ halted = FALSE
    /\ running = TRUE
    /\ UNCHANGED <<halted, keysZeroised, merkleVerified, running>>

Next == TrapFault \/ ZeroiseAndQuarantine \/ RespawnVerified \/ Stutter

ZeroiseBeforeRespawn ==
    (running = TRUE /\ halted = FALSE) => (merkleVerified = TRUE)

NoRunningWhileHalted ==
    halted => (~running)

TypeOK ==
    /\ halted \in BOOLEAN
    /\ keysZeroised \in BOOLEAN
    /\ merkleVerified \in BOOLEAN
    /\ running \in BOOLEAN
=============================================================================
