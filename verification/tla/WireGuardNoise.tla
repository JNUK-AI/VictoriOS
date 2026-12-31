-------------------------- MODULE WireGuardNoise --------------------------
EXTENDS Naturals

VARIABLES mac1Valid, handshakeDone, keyInstalled, replySent

Init ==
    /\ mac1Valid = FALSE
    /\ handshakeDone = FALSE
    /\ keyInstalled = FALSE
    /\ replySent = FALSE

DropInvalidMac1 ==
    /\ mac1Valid = FALSE
    /\ replySent' = FALSE
    /\ keyInstalled' = FALSE
    /\ UNCHANGED <<mac1Valid, handshakeDone>>

AcceptValidMac1 ==
    /\ mac1Valid = FALSE
    /\ handshakeDone = FALSE
    /\ mac1Valid' = TRUE
    /\ UNCHANGED <<handshakeDone, keyInstalled, replySent>>

CompleteHandshake ==
    /\ mac1Valid = TRUE
    /\ handshakeDone = FALSE
    /\ handshakeDone' = TRUE
    /\ keyInstalled' = TRUE
    /\ replySent' = TRUE
    /\ UNCHANGED mac1Valid

Stutter ==
    /\ handshakeDone = TRUE
    /\ UNCHANGED <<mac1Valid, handshakeDone, keyInstalled, replySent>>

Next == DropInvalidMac1 \/ AcceptValidMac1 \/ CompleteHandshake \/ Stutter

NoUnauthKeyOrReply ==
    (~mac1Valid) => (~keyInstalled /\ ~replySent)

TypeOK ==
    /\ mac1Valid \in BOOLEAN
    /\ handshakeDone \in BOOLEAN
    /\ keyInstalled \in BOOLEAN
    /\ replySent \in BOOLEAN
=============================================================================
