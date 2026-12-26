-------------------------- MODULE TlbShootdownTso ---------------------------
EXTENDS Naturals, FiniteSets

(*
 * x86-TSO Dekker ordering model for include/victorios/smp/TlbShootdown.hpp:
 *   Initiator: ClearPte -> InitiatorFence -> CollectTargets(visibleCr3) -> AckTarget -> ReclaimFrame
 *   Peer:      BufferActiveCr3 -> PeerFence -> LoadPteIntoTlb
 *)

CONSTANTS Targets, MaxGen

VARIABLES
    pteCleared,
    initiatorFenced,
    shootGen,
    issued,
    pending,
    peerCr3Buf,
    peerCr3Vis,
    peerFenced,
    targetStale,
    aborted,
    frameReclaimed,
    online

vars == <<pteCleared, initiatorFenced, shootGen, issued, pending,
          peerCr3Buf, peerCr3Vis, peerFenced, targetStale, aborted,
          frameReclaimed, online>>

TypeOK ==
    /\ pteCleared \in BOOLEAN
    /\ initiatorFenced \in BOOLEAN
    /\ shootGen \in 0..MaxGen
    /\ issued \in BOOLEAN
    /\ pending \subseteq Targets
    /\ peerCr3Buf \in [Targets -> BOOLEAN]
    /\ peerCr3Vis \in [Targets -> BOOLEAN]
    /\ peerFenced \in [Targets -> BOOLEAN]
    /\ targetStale \in [Targets -> BOOLEAN]
    /\ aborted \in BOOLEAN
    /\ frameReclaimed \in BOOLEAN
    /\ online \in [Targets -> BOOLEAN]

ClearPte ==
    /\ ~pteCleared
    /\ ~frameReclaimed
    /\ pteCleared' = TRUE
    /\ initiatorFenced' = FALSE
    /\ aborted' = FALSE
    /\ UNCHANGED <<shootGen, issued, pending, peerCr3Buf, peerCr3Vis, peerFenced,
                   targetStale, frameReclaimed, online>>

InitiatorFence ==
    /\ pteCleared
    /\ ~initiatorFenced
    /\ initiatorFenced' = TRUE
    /\ UNCHANGED <<pteCleared, shootGen, issued, pending, peerCr3Buf, peerCr3Vis, peerFenced,
                   targetStale, aborted, frameReclaimed, online>>

PeerSwitchToVictimCr3(t) ==
    /\ online[t]
    /\ ~peerCr3Buf[t]
    /\ peerCr3Buf' = [peerCr3Buf EXCEPT ![t] = TRUE]
    /\ peerFenced' = [peerFenced EXCEPT ![t] = FALSE]
    /\ UNCHANGED <<pteCleared, initiatorFenced, shootGen, issued, pending,
                   peerCr3Vis, targetStale, aborted, frameReclaimed, online>>

PeerFenceAndLoadTlb(t) ==
    /\ online[t]
    /\ peerCr3Buf[t]
    /\ ~peerCr3Vis[t]
    /\ peerCr3Vis' = [peerCr3Vis EXCEPT ![t] = TRUE]
    /\ peerFenced' = [peerFenced EXCEPT ![t] = TRUE]
    /\ targetStale' = [targetStale EXCEPT ![t] = IF ~pteCleared THEN TRUE ELSE targetStale[t]]
    /\ UNCHANGED <<pteCleared, initiatorFenced, shootGen, issued, pending,
                   peerCr3Buf, aborted, frameReclaimed, online>>

InitiateShootdown ==
    /\ pteCleared
    /\ initiatorFenced
    /\ ~frameReclaimed
    /\ ~issued
    /\ pending = {}
    /\ shootGen < MaxGen
    /\ ~aborted
    /\ shootGen' = shootGen + 1
    /\ issued' = TRUE
    /\ pending' = {t \in Targets : online[t] /\ (peerCr3Vis[t] \/ targetStale[t])}
    /\ UNCHANGED <<pteCleared, initiatorFenced, peerCr3Buf, peerCr3Vis, peerFenced,
                   targetStale, aborted, frameReclaimed, online>>

AckTarget(t) ==
    /\ t \in pending
    /\ online[t]
    /\ pending' = pending \ {t}
    /\ targetStale' = [targetStale EXCEPT ![t] = FALSE]
    /\ UNCHANGED <<pteCleared, initiatorFenced, shootGen, issued,
                   peerCr3Buf, peerCr3Vis, peerFenced, aborted, frameReclaimed, online>>

TimeoutAbort ==
    /\ pteCleared
    /\ pending /= {}
    /\ ~aborted
    /\ aborted' = TRUE
    /\ UNCHANGED <<pteCleared, initiatorFenced, shootGen, issued, pending,
                   peerCr3Buf, peerCr3Vis, peerFenced, targetStale, frameReclaimed, online>>

ReclaimFrame ==
    /\ pteCleared
    /\ initiatorFenced
    /\ issued
    /\ pending = {}
    /\ ~aborted
    /\ ~frameReclaimed
    /\ frameReclaimed' = TRUE
    /\ UNCHANGED <<pteCleared, initiatorFenced, shootGen, issued, pending,
                   peerCr3Buf, peerCr3Vis, peerFenced, targetStale, aborted, online>>

ResetCycle ==
    /\ frameReclaimed
    /\ pteCleared' = FALSE
    /\ initiatorFenced' = FALSE
    /\ issued' = FALSE
    /\ pending' = {}
    /\ peerCr3Buf' = [t \in Targets |-> FALSE]
    /\ peerCr3Vis' = [t \in Targets |-> FALSE]
    /\ peerFenced' = [t \in Targets |-> FALSE]
    /\ targetStale' = [t \in Targets |-> FALSE]
    /\ aborted' = FALSE
    /\ frameReclaimed' = FALSE
    /\ UNCHANGED <<shootGen, online>>

Terminated ==
    /\ (aborted /\ pending = {}) \/ (shootGen = MaxGen /\ ~issued /\ ~frameReclaimed)
    /\ UNCHANGED vars

Init ==
    /\ pteCleared = FALSE
    /\ initiatorFenced = FALSE
    /\ shootGen = 0
    /\ issued = FALSE
    /\ pending = {}
    /\ peerCr3Buf = [t \in Targets |-> FALSE]
    /\ peerCr3Vis = [t \in Targets |-> FALSE]
    /\ peerFenced = [t \in Targets |-> FALSE]
    /\ targetStale = [t \in Targets |-> FALSE]
    /\ aborted = FALSE
    /\ frameReclaimed = FALSE
    /\ online = [t \in Targets |-> TRUE]

Next ==
    \/ ClearPte
    \/ InitiatorFence
    \/ \E t \in Targets : PeerSwitchToVictimCr3(t)
    \/ \E t \in Targets : PeerFenceAndLoadTlb(t)
    \/ InitiateShootdown
    \/ \E t \in Targets : AckTarget(t)
    \/ TimeoutAbort
    \/ ReclaimFrame
    \/ ResetCycle
    \/ Terminated

Spec ==
    /\ Init
    /\ [][Next]_vars
    /\ \A t \in Targets : WF_vars(AckTarget(t))
    /\ WF_vars(ReclaimFrame)

NoStaleTlbOnReclaimedFrame ==
    frameReclaimed => (\A t \in Targets : online[t] => ~targetStale[t])

NoReclaimWhilePendingOrAborted ==
    frameReclaimed => (pending = {} /\ ~aborted)

ShootdownEventuallyCompletes ==
    []((pteCleared /\ shootGen > 0 /\ pending /= {} /\ ~aborted) => <>(pending = {} \/ aborted))

=============================================================================
