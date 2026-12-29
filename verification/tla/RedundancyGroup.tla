---- MODULE RedundancyGroup ----
EXTENDS Integers, FiniteSets

(* Models Active-Standby (V=1, S=1) capability-gated output cutover with EDAC UE,
   heartbeat timeout, revocation-before-promotion, and clean standby replenishment. *)

Roles == {"ActivePrimary", "HotStandby", "Quarantined"}
Replicas == {0, 1}

VARIABLES role, gateOpen, lastAction

vars == <<role, gateOpen, lastAction>>

TypeOK ==
    /\ role \in [Replicas -> Roles]
    /\ gateOpen \in [Replicas -> BOOLEAN]
    /\ lastAction \in {"Init", "Heartbeat", "EdacUeCutover", "TimeoutCutover", "Replenish"}

Init ==
    /\ role = [r \in Replicas |-> IF r = 0 THEN "ActivePrimary" ELSE "HotStandby"]
    /\ gateOpen = [r \in Replicas |-> r = 0]
    /\ lastAction = "Init"

(* Primary keeps running normally on heartbeat refresh. *)
Heartbeat(r) ==
    /\ role[r] \in {"ActivePrimary", "HotStandby"}
    /\ UNCHANGED <<role, gateOpen>>
    /\ lastAction' = "Heartbeat"

(* Atomic revoke-before-promote cutover on EDAC UE or heartbeat expiry. *)
FaultAndCutover(p, reason) ==
    /\ role[p] = "ActivePrimary"
    /\ LET other == IF p = 0 THEN 1 ELSE 0 IN
       IF role[other] = "HotStandby"
       THEN /\ role' = [role EXCEPT ![p] = "Quarantined", ![other] = "ActivePrimary"]
            /\ gateOpen' = [gateOpen EXCEPT ![p] = FALSE, ![other] = TRUE]
       ELSE /\ role' = [role EXCEPT ![p] = "Quarantined"]
            /\ gateOpen' = [gateOpen EXCEPT ![p] = FALSE]
    /\ lastAction' = reason

(* A quarantined replica returns strictly as a gated HotStandby, or ActivePrimary only if no gate is open. *)
Replenish(r) ==
    /\ role[r] = "Quarantined"
    /\ LET other == IF r = 0 THEN 1 ELSE 0 IN
       IF role[other] = "ActivePrimary"
       THEN /\ role' = [role EXCEPT ![r] = "HotStandby"]
            /\ gateOpen' = [gateOpen EXCEPT ![r] = FALSE]
       ELSE /\ role' = [role EXCEPT ![r] = "ActivePrimary"]
            /\ gateOpen' = [gateOpen EXCEPT ![r] = TRUE]
    /\ lastAction' = "Replenish"

Next ==
    \/ \E r \in Replicas : Heartbeat(r)
    \/ \E p \in Replicas : FaultAndCutover(p, "EdacUeCutover")
    \/ \E p \in Replicas : FaultAndCutover(p, "TimeoutCutover")
    \/ \E r \in Replicas : Replenish(r)

(* Zero split-brain: at most one replica ever holds an open output gate. *)
NoSplitBrain ==
    Cardinality({r \in Replicas : gateOpen[r] = TRUE}) <= 1

(* Quarantined replicas never retain an open output gate. *)
QuarantinedNeverActive ==
    \A r \in Replicas : role[r] = "Quarantined" => gateOpen[r] = FALSE

(* Hot-standby shadows always keep their output gate strictly closed. *)
StandbyGateClosed ==
    \A r \in Replicas : role[r] = "HotStandby" => gateOpen[r] = FALSE

(* Every open output gate belongs exclusively to an ActivePrimary replica. *)
GateImpliesPrimary ==
    \A r \in Replicas : gateOpen[r] = TRUE => role[r] = "ActivePrimary"

Spec == Init /\ [][Next]_vars
====
