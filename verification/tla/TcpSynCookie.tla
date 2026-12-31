---- MODULE TcpSynCookie ----
EXTENDS Naturals

VARIABLES state, cookieIssued, ackValid, established

Init ==
    /\ state = "LISTEN"
    /\ cookieIssued = FALSE
    /\ ackValid = FALSE
    /\ established = FALSE

ReceiveSyn ==
    /\ state = "LISTEN"
    /\ cookieIssued' = TRUE
    /\ state' = "SYN_COOKIE_SENT"
    /\ UNCHANGED <<ackValid, established>>

ReceiveBadAck ==
    /\ state = "SYN_COOKIE_SENT"
    /\ ackValid' = FALSE
    /\ state' = "LISTEN"
    /\ cookieIssued' = FALSE
    /\ established' = FALSE

ReceiveGoodAck ==
    /\ state = "SYN_COOKIE_SENT"
    /\ cookieIssued = TRUE
    /\ ackValid' = TRUE
    /\ established' = TRUE
    /\ state' = "ESTABLISHED"
    /\ UNCHANGED <<cookieIssued>>

Close ==
    /\ state = "ESTABLISHED"
    /\ state' = "LISTEN"
    /\ cookieIssued' = FALSE
    /\ ackValid' = FALSE
    /\ established' = FALSE

Next == ReceiveSyn \/ ReceiveBadAck \/ ReceiveGoodAck \/ Close

Spec == Init /\ [][Next]_<<state, cookieIssued, ackValid, established>>

SafetyInvariant ==
    (established = TRUE) => (cookieIssued = TRUE /\ ackValid = TRUE)
====
