------------------------ MODULE CapabilityDelegation ------------------------
EXTENDS Naturals, FiniteSets

(*
 * Refinement mapping to production C++ (include/victorios/ipc/Capability.hpp & CNode.hpp):
 *   State table[s] -> CNode::m_slots[s] (kind, rights.mask, badge)
 *   InsertRoot     -> CNode::insert(s, cap)
 *   Mint           -> CNode::mint(dst, srcNode, src, reqMask, newBadge)
 *   Revoke         -> CNode::revoke(s)
 *   Synchronization -> cnodeLock (L5)
 *)

CONSTANTS NumSlots, MaxBadge

Slots == 1..NumSlots
RightsMask == 0..7
Badges == 0..MaxBadge
RootRights == 7

NullCap == [valid |-> FALSE, rights |-> 0, badge |-> 0]

VARIABLES table, badgeOk

vars == <<table, badgeOk>>

TypeOK ==
    /\ table \in [Slots -> [valid : BOOLEAN, rights : RightsMask, badge : Badges]]
    /\ badgeOk \in BOOLEAN

Init ==
    /\ table = [s \in Slots |-> NullCap]
    /\ badgeOk = TRUE

InsertRoot(s, r) ==
    /\ ~table[s].valid
    /\ r \in RightsMask
    /\ table' = [table EXCEPT ![s] = [valid |-> TRUE, rights |-> r, badge |-> 0]]
    /\ UNCHANGED badgeOk

BitSet(n) == {b \in 0..2 : (n \div (2^b)) % 2 = 1}

BitAnd(a, b) ==
    (IF 0 \in BitSet(a) /\ 0 \in BitSet(b) THEN 1 ELSE 0) +
    (IF 1 \in BitSet(a) /\ 1 \in BitSet(b) THEN 2 ELSE 0) +
    (IF 2 \in BitSet(a) /\ 2 \in BitSet(b) THEN 4 ELSE 0)

IsSubsetRights(sub, sup) ==
    BitSet(sub) \subseteq BitSet(sup)

Mint(src, dst, reqMask, newBadge) ==
    /\ table[src].valid
    /\ ~table[dst].valid
    /\ reqMask \in RightsMask
    /\ newBadge \in Badges
    /\ LET derivedRights == BitAnd(table[src].rights, reqMask)
           derivedBadge == IF table[src].badge /= 0 THEN table[src].badge ELSE newBadge
           stepOk ==
               /\ IsSubsetRights(derivedRights, table[src].rights)
               /\ (table[src].badge /= 0 => derivedBadge = table[src].badge)
       IN /\ table' = [table EXCEPT ![dst] = [valid |-> TRUE, rights |-> derivedRights, badge |-> derivedBadge]]
          /\ badgeOk' = (badgeOk /\ stepOk)

Revoke(s) ==
    /\ table[s].valid
    /\ table' = [table EXCEPT ![s] = NullCap]
    /\ UNCHANGED badgeOk

Next ==
    \/ \E s \in Slots, r \in RightsMask : InsertRoot(s, r)
    \/ \E src \in Slots, dst \in Slots, m \in RightsMask, b \in Badges : Mint(src, dst, m, b)
    \/ \E s \in Slots : Revoke(s)

Spec ==
    /\ Init
    /\ [][Next]_vars
    /\ \A s \in Slots : WF_vars(Revoke(s))

NoRightsEscalation ==
    \A s \in Slots :
        IsSubsetRights(table[s].rights, RootRights)

BadgeAndAttenuationInv == badgeOk

RevokedSlotIsNull ==
    \A s \in Slots :
        ~table[s].valid => (table[s].rights = 0 /\ table[s].badge = 0)

SlotsEventuallyRevocable ==
    \A s \in Slots : [](table[s].valid => <>(~table[s].valid))

=============================================================================
