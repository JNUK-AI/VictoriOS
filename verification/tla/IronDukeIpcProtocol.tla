------------------------ MODULE IronDukeIpcProtocol ------------------------
EXTENDS Naturals

(*
 * Refinement mapping to VictoriOS Iron Duke IPC bridge:
 *   userspace/vfs/VfsIronDukeMount.cpp -> vfs state, open handles, ext2Alive
 *   userspace/ironduke/IronDukeDispatch.cpp -> keyLatched, lockRank
 *   userspace/blk/BlkMain.cpp -> blkServing
 *
 * Monotonic lock rank ordering:
 *   0 = unlocked, 1 = dispatch, 2 = rwLock, 3 = blkTransport, 4 = commit
 *)

CONSTANTS MaxHandles

VARIABLES
    idAlive,
    ext2Alive,
    keyLatched,
    keyOwnerBadge,
    openHandles,
    disconnectedHandles,
    lockRank,
    blkServing

vars == <<idAlive, ext2Alive, keyLatched, keyOwnerBadge, openHandles, disconnectedHandles, lockRank, blkServing>>

VfsIronDukeBadge == 7

TypeOK ==
    /\ idAlive \in BOOLEAN
    /\ ext2Alive \in BOOLEAN
    /\ keyLatched \in BOOLEAN
    /\ keyOwnerBadge \in {0, 5, 6, 7}
    /\ openHandles \in 0..MaxHandles
    /\ disconnectedHandles \in 0..MaxHandles
    /\ lockRank \in 0..4
    /\ blkServing \in BOOLEAN

Init ==
    /\ idAlive = TRUE
    /\ ext2Alive = TRUE
    /\ keyLatched = FALSE
    /\ keyOwnerBadge = 0
    /\ openHandles = 0
    /\ disconnectedHandles = 0
    /\ lockRank = 0
    /\ blkServing = TRUE

Handshake(badge) ==
    /\ idAlive
    /\ ~keyLatched
    /\ badge = VfsIronDukeBadge
    /\ keyLatched' = TRUE
    /\ keyOwnerBadge' = badge
    /\ UNCHANGED <<idAlive, ext2Alive, openHandles, disconnectedHandles, lockRank, blkServing>>

OpenHandle ==
    /\ idAlive
    /\ keyLatched
    /\ openHandles < MaxHandles
    /\ openHandles' = openHandles + 1
    /\ UNCHANGED <<idAlive, ext2Alive, keyLatched, keyOwnerBadge, disconnectedHandles, lockRank, blkServing>>

AcquireLock(nextRank) ==
    /\ idAlive
    /\ nextRank \in 1..4
    /\ lockRank < nextRank
    /\ lockRank' = nextRank
    /\ UNCHANGED <<idAlive, ext2Alive, keyLatched, keyOwnerBadge, openHandles, disconnectedHandles, blkServing>>

ReleaseLocks ==
    /\ lockRank > 0
    /\ lockRank' = 0
    /\ UNCHANGED <<idAlive, ext2Alive, keyLatched, keyOwnerBadge, openHandles, disconnectedHandles, blkServing>>

CloseHandle ==
    /\ openHandles > 0
    /\ openHandles' = openHandles - 1
    /\ UNCHANGED <<idAlive, ext2Alive, keyLatched, keyOwnerBadge, disconnectedHandles, lockRank, blkServing>>

IronDukeDisconnect ==
    /\ idAlive
    /\ idAlive' = FALSE
    /\ disconnectedHandles' = openHandles
    /\ openHandles' = 0
    /\ lockRank' = 0
    /\ UNCHANGED <<ext2Alive, keyLatched, keyOwnerBadge, blkServing>>

StayDisconnected ==
    /\ ~idAlive
    /\ UNCHANGED vars

Next ==
    \/ Handshake(VfsIronDukeBadge)
    \/ OpenHandle
    \/ \E r \in 1..4 : AcquireLock(r)
    \/ ReleaseLocks
    \/ CloseHandle
    \/ IronDukeDisconnect
    \/ StayDisconnected

Spec == Init /\ [][Next]_vars

KeyOwnerInvariant == keyLatched => keyOwnerBadge = VfsIronDukeBadge
Ext2IsolationInvariant == ext2Alive = TRUE
DisconnectInvariant == (~idAlive) => (openHandles = 0 /\ lockRank = 0)
LockRankInvariant == (lockRank > 0) => (idAlive /\ blkServing)
HandleBoundInvariant == openHandles + disconnectedHandles <= MaxHandles

=============================================================================
