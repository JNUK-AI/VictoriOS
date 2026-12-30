---- MODULE RedundancyGroup ----
EXTENDS Integers, FiniteSets

(* Models Active-Standby (V=1, S=1) capability-gated output cutover with EDAC UE,
   heartbeat timeout, revocation-before-promotion, and clean standby replenishment. *)

Roles == {"ActivePrimary", "HotStandby", "Quarantined"}
Replicas == {0, 1}

VARIABLES role, gateOpen, hwReady, wakeTimedOut, lastAction

vars == <<role, gateOpen, hwReady, wakeTimedOut, lastAction>>

TypeOK ==
    /\ role \in [Replicas -> Roles]
    /\ gateOpen \in [Replicas -> BOOLEAN]
    /\ hwReady \in [Replicas -> BOOLEAN]
    /\ wakeTimedOut \in [Replicas -> BOOLEAN]
    /\ lastAction \in {"Init", "Heartbeat", "StandbyTimeout", "EdacUeCutover", "TimeoutCutover", "Replenish"}

Init ==
    /\ role = [r \in Replicas |-> IF r = 0 THEN "ActivePrimary" ELSE "HotStandby"]
    /\ gateOpen = [r \in Replicas |-> r = 0]
    /\ hwReady = [r \in Replicas |-> r = 0]
    /\ wakeTimedOut = [r \in Replicas |-> FALSE]
    /\ lastAction = "Init"

(* Hot-standby idle receive timer may expire concurrently with failover promotion. *)
StandbyTimeout(r) ==
    /\ role[r] = "HotStandby"
    /\ wakeTimedOut' = [wakeTimedOut EXCEPT ![r] = TRUE]
    /\ UNCHANGED <<role, gateOpen, hwReady>>
    /\ lastAction' = "StandbyTimeout"

(* Replica clears stale wake timeout and initialises hardware once promoted to ActivePrimary. *)
Heartbeat(r) ==
    /\ role[r] \in {"ActivePrimary", "HotStandby"}
    /\ wakeTimedOut' = [wakeTimedOut EXCEPT ![r] = FALSE]
    /\ hwReady' = [hwReady EXCEPT ![r] = (role[r] = "ActivePrimary")]
    /\ UNCHANGED <<role, gateOpen>>
    /\ lastAction' = "Heartbeat"

(* Atomic revoke-before-promote cutover clears wakeTimedOut on the promoted standby. *)
FaultAndCutover(p, reason) ==
    /\ role[p] = "ActivePrimary"
    /\ LET other == IF p = 0 THEN 1 ELSE 0 IN
       IF role[other] = "HotStandby"
       THEN /\ role' = [role EXCEPT ![p] = "Quarantined", ![other] = "ActivePrimary"]
            /\ gateOpen' = [gateOpen EXCEPT ![p] = FALSE, ![other] = TRUE]
            /\ hwReady' = [hwReady EXCEPT ![p] = FALSE, ![other] = FALSE]
            /\ wakeTimedOut' = [wakeTimedOut EXCEPT ![p] = FALSE, ![other] = FALSE]
       ELSE /\ role' = [role EXCEPT ![p] = "Quarantined"]
            /\ gateOpen' = [gateOpen EXCEPT ![p] = FALSE]
            /\ hwReady' = [hwReady EXCEPT ![p] = FALSE]
            /\ wakeTimedOut' = [wakeTimedOut EXCEPT ![p] = FALSE]
    /\ lastAction' = reason

(* A quarantined replica returns strictly as a gated HotStandby, or ActivePrimary only if no gate is open. *)
Replenish(r) ==
    /\ role[r] = "Quarantined"
    /\ LET other == IF r = 0 THEN 1 ELSE 0 IN
       IF role[other] = "ActivePrimary"
       THEN /\ role' = [role EXCEPT ![r] = "HotStandby"]
            /\ gateOpen' = [gateOpen EXCEPT ![r] = FALSE]
            /\ hwReady' = [hwReady EXCEPT ![r] = FALSE]
       ELSE /\ role' = [role EXCEPT ![r] = "ActivePrimary"]
            /\ gateOpen' = [gateOpen EXCEPT ![r] = TRUE]
            /\ hwReady' = [hwReady EXCEPT ![r] = TRUE]
    /\ wakeTimedOut' = [wakeTimedOut EXCEPT ![r] = FALSE]
    /\ lastAction' = "Replenish"

Next ==
    \/ \E r \in Replicas : StandbyTimeout(r)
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

(* A promoted ActivePrimary never carries a stale wakeTimedOut flag from standby sleep. *)
NoStaleTimeoutOnPromotion ==
    \A r \in Replicas : role[r] = "ActivePrimary" => wakeTimedOut[r] = FALSE

(* Hot-standby replicas never hold initialised live hardware ownership. *)
StandbyNeverHoldsHw ==
    \A r \in Replicas : role[r] = "HotStandby" => hwReady[r] = FALSE

(* Quarantined replicas never retain initialised live hardware ownership. *)
QuarantinedNeverHoldsHw ==
    \A r \in Replicas : role[r] = "Quarantined" => hwReady[r] = FALSE

Spec == Init /\ [][Next]_vars
====
