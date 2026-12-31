---- MODULE CoreDomainSched ----
EXTENDS Naturals

CONSTANTS Domains
VARIABLES sib0, sib1, blocked

Init ==
    /\ sib0 = "Idle"
    /\ sib1 = "Idle"
    /\ blocked = 0

IsSecret(d) == d \in {"TrustedKernel", "SecretHolder"}

SafePair(a, b) ==
    /\ ~(IsSecret(a) /\ b = "UntrustedParser")
    /\ ~(IsSecret(b) /\ a = "UntrustedParser")

ScheduleSib0(d) ==
    IF SafePair(d, sib1)
    THEN /\ sib0' = d
         /\ UNCHANGED <<sib1, blocked>>
    ELSE /\ blocked' = IF blocked < 4 THEN blocked + 1 ELSE blocked
         /\ UNCHANGED <<sib0, sib1>>

ScheduleSib1(d) ==
    IF SafePair(sib0, d)
    THEN /\ sib1' = d
         /\ UNCHANGED <<sib0, blocked>>
    ELSE /\ blocked' = IF blocked < 4 THEN blocked + 1 ELSE blocked
         /\ UNCHANGED <<sib0, sib1>>

Next ==
    \E d \in Domains : ScheduleSib0(d) \/ ScheduleSib1(d)

Spec == Init /\ [][Next]_<<sib0, sib1, blocked>>

SafetyInvariant == SafePair(sib0, sib1)
====
