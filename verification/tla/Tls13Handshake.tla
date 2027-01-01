-------------------------- MODULE Tls13Handshake --------------------------
EXTENDS Naturals

VARIABLES state, version, group, certVerified, cvVerified, finVerified, keysDerived

Init ==
    /\ state = "Start"
    /\ version = 0
    /\ group = 0
    /\ certVerified = FALSE
    /\ cvVerified = FALSE
    /\ finVerified = FALSE
    /\ keysDerived = FALSE

SendClientHello ==
    /\ state = "Start"
    /\ state' = "WaitServerHello"
    /\ version' = 772
    /\ group' = 4588
    /\ UNCHANGED <<certVerified, cvVerified, finVerified, keysDerived>>

AcceptServerHello ==
    /\ state = "WaitServerHello"
    /\ version = 772
    /\ group = 4588
    /\ state' = "HandshakeReady"
    /\ UNCHANGED <<version, group, certVerified, cvVerified, finVerified, keysDerived>>

RejectDowngrade ==
    /\ state = "WaitServerHello"
    /\ state' = "Failed"
    /\ version' = 771
    /\ group' = 0
    /\ certVerified' = FALSE
    /\ cvVerified' = FALSE
    /\ finVerified' = FALSE
    /\ keysDerived' = FALSE

DeriveHandshakeKeys ==
    /\ state = "HandshakeReady"
    /\ version = 772
    /\ group = 4588
    /\ state' = "WaitEncryptedExtensions"
    /\ UNCHANGED <<version, group, certVerified, cvVerified, finVerified, keysDerived>>

AcceptEncryptedExtensions ==
    /\ state = "WaitEncryptedExtensions"
    /\ state' = "WaitCertificate"
    /\ UNCHANGED <<version, group, certVerified, cvVerified, finVerified, keysDerived>>

AcceptCertificate ==
    /\ state = "WaitCertificate"
    /\ state' = "WaitCertificateVerify"
    /\ certVerified' = TRUE
    /\ UNCHANGED <<version, group, cvVerified, finVerified, keysDerived>>

AcceptCertificateVerify ==
    /\ state = "WaitCertificateVerify"
    /\ certVerified = TRUE
    /\ state' = "WaitFinished"
    /\ cvVerified' = TRUE
    /\ UNCHANGED <<version, group, certVerified, finVerified, keysDerived>>

AcceptFinished ==
    /\ state = "WaitFinished"
    /\ certVerified = TRUE
    /\ cvVerified = TRUE
    /\ state' = "Connected"
    /\ finVerified' = TRUE
    /\ keysDerived' = TRUE
    /\ UNCHANGED <<version, group, certVerified, cvVerified>>

FailHandshake ==
    /\ state \in {"HandshakeReady", "WaitEncryptedExtensions", "WaitCertificate", "WaitCertificateVerify", "WaitFinished"}
    /\ state' = "Failed"
    /\ certVerified' = FALSE
    /\ cvVerified' = FALSE
    /\ finVerified' = FALSE
    /\ keysDerived' = FALSE
    /\ UNCHANGED <<version, group>>

Stutter ==
    /\ state \in {"Connected", "Failed"}
    /\ UNCHANGED <<state, version, group, certVerified, cvVerified, finVerified, keysDerived>>

Next ==
    \/ SendClientHello
    \/ AcceptServerHello
    \/ RejectDowngrade
    \/ DeriveHandshakeKeys
    \/ AcceptEncryptedExtensions
    \/ AcceptCertificate
    \/ AcceptCertificateVerify
    \/ AcceptFinished
    \/ FailHandshake
    \/ Stutter

NoLegacyDowngrade ==
    (state = "Connected") => (version = 772 /\ group = 4588 /\ keysDerived = TRUE)

NoUnauthenticatedConnect ==
    (state = "Connected") => (certVerified = TRUE /\ cvVerified = TRUE /\ finVerified = TRUE)

TypeOK ==
    /\ state \in {"Start", "WaitServerHello", "HandshakeReady", "WaitEncryptedExtensions", "WaitCertificate", "WaitCertificateVerify", "WaitFinished", "Connected", "Failed"}
    /\ version \in {0, 771, 772}
    /\ group \in {0, 4588}
    /\ certVerified \in BOOLEAN
    /\ cvVerified \in BOOLEAN
    /\ finVerified \in BOOLEAN
    /\ keysDerived \in BOOLEAN
=============================================================================
