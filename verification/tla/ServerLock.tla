---------------------------- MODULE ServerLock ------------------------------
EXTENDS Naturals, FiniteSets

(*
 * Refinement mapping to production C++ (include/victorios/sys/ServerLock.hpp):
 *   State readers -> UserRwLock::m_state & kRwReaderMask
 *   State writers -> set of threads holding UserRwLock write bit
 *)

CONSTANTS MaxReaders, MaxWriters

VARIABLES readers, writers

vars == <<readers, writers>>

TypeOK ==
    /\ readers \subseteq 1..MaxReaders
    /\ writers \subseteq 1..MaxWriters

AcquireRead(r) ==
    /\ writers = {}
    /\ r \notin readers
    /\ readers' = readers \cup {r}
    /\ UNCHANGED writers

ReleaseRead(r) ==
    /\ r \in readers
    /\ readers' = readers \ {r}
    /\ UNCHANGED writers

AcquireWrite(w) ==
    /\ writers = {}
    /\ readers = {}
    /\ w \notin writers
    /\ writers' = writers \cup {w}
    /\ UNCHANGED readers

ReleaseWrite(w) ==
    /\ w \in writers
    /\ writers' = writers \ {w}
    /\ UNCHANGED readers

Init ==
    /\ readers = {}
    /\ writers = {}

Next ==
    \/ \E r \in 1..MaxReaders : AcquireRead(r) \/ ReleaseRead(r)
    \/ \E w \in 1..MaxWriters : AcquireWrite(w) \/ ReleaseWrite(w)

Spec ==
    /\ Init
    /\ [][Next]_vars
    /\ \A w \in 1..MaxWriters : WF_vars(ReleaseWrite(w))
    /\ \A r \in 1..MaxReaders : WF_vars(ReleaseRead(r))

WriterMutualExclusion ==
    Cardinality(writers) <= 1

ReaderWriterExclusion ==
    (writers /= {}) => (readers = {})

WriterEventuallyReleases ==
    []((writers /= {}) => <>(writers = {}))

=============================================================================
