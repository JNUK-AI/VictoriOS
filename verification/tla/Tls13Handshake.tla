-------------------------- MODULE Tls13Handshake --------------------------
EXTENDS Naturals

VARIABLES state, version, group, keysDerived

Init ==
    /\ state = "Start"
    /\ version = 0
    /\ group = 0
    /\ keysDerived = FALSE

SendClientHello ==
    /\ state = "Start"
    /\ state' = "WaitServerHello"
    /\ version' = 772
    /\ group' = 4588
    /\ UNCHANGED keysDerived

AcceptServerHello ==
    /\ state = "WaitServerHello"
    /\ version = 772
    /\ group = 4588
    /\ state' = "HandshakeReady"
    /\ UNCHANGED <<version, group, keysDerived>>

RejectDowngrade ==
    /\ state = "WaitServerHello"
    /\ state' = "Failed"
    /\ version' = 771
    /\ group' = 0
    /\ keysDerived' = FALSE

DeriveKeys ==
    /\ state = "HandshakeReady"
    /\ version = 772
    /\ group = 4588
    /\ state' = "Connected"
    /\ keysDerived' = TRUE
    /\ UNCHANGED <<version, group>>

Stutter ==
    /\ state \in {"Connected", "Failed"}
    /\ UNCHANGED <<state, version, group, keysDerived>>

Next == SendClientHello \/ AcceptServerHello \/ RejectDowngrade \/ DeriveKeys \/ Stutter

NoLegacyDowngrade ==
    (state = "Connected") => (version = 772 /\ group = 4588 /\ keysDerived = TRUE)

TypeOK ==
    /\ state \in {"Start", "WaitServerHello", "HandshakeReady", "Connected", "Failed"}
    /\ version \in {0, 771, 772}
    /\ group \in {0, 4588}
    /\ keysDerived \in BOOLEAN
=============================================================================
