-------------------------- MODULE PerCpuScheduler ---------------------------
EXTENDS Naturals, FiniteSets

(*
 * Refinement mapping to production C++ (include/victorios/sched/Scheduler.hpp):
 *   State queue[c]   -> Scheduler::m_runQueues[c]
 *   State current[c] -> Scheduler::m_cpuCurrent[c]
 *   State onlineCpus -> Scheduler::m_cpuCount
 *   Pinned thread    -> ThreadControlBlock::pinToBsp == true (must stay on CPU 0)
 *   StealThread      -> Scheduler::stealReadyThread(dst, src)
 *)

CONSTANTS NumCpus, Threads, PinnedThreads

Cpus == 0..(NumCpus - 1)
AllRun == Threads \cup {"idle"}

VARIABLES queue, current

vars == <<queue, current>>

TypeOK ==
    /\ queue \in [Cpus -> SUBSET Threads]
    /\ current \in [Cpus -> AllRun]

NoDuplicateQueue ==
    \A c1 \in Cpus, c2 \in Cpus :
        c1 /= c2 => (queue[c1] \cap queue[c2] = {})

NoDuplicateRunning ==
    \A c1 \in Cpus, c2 \in Cpus :
        (c1 /= c2 /\ current[c1] /= "idle") => (current[c1] /= current[c2])

ThreadConservation ==
    LET queued == UNION {queue[c] : c \in Cpus}
        running == {current[c] : c \in Cpus} \ {"idle"}
    IN (queued \cup running = Threads) /\ (queued \cap running = {})

PinnedOnBspOnly ==
    /\ \A p \in PinnedThreads : \A c \in Cpus : c /= 0 => (p \notin queue[c] /\ current[c] /= p)

Dispatch(c) ==
    /\ current[c] = "idle"
    /\ queue[c] /= {}
    /\ \E t \in queue[c] :
        /\ queue' = [queue EXCEPT ![c] = queue[c] \ {t}]
        /\ current' = [current EXCEPT ![c] = t]

Steal(dst, src) ==
    /\ dst /= src
    /\ current[dst] = "idle"
    /\ \E t \in (queue[src] \ PinnedThreads) :
        /\ queue' = [queue EXCEPT ![src] = queue[src] \ {t}, ![dst] = queue[dst] \cup {t}]
        /\ UNCHANGED current

YieldBack(c) ==
    /\ current[c] /= "idle"
    /\ queue' = [queue EXCEPT ![c] = queue[c] \cup {current[c]}]
    /\ current' = [current EXCEPT ![c] = "idle"]

Init ==
    /\ queue = [c \in Cpus |-> IF c = 0 THEN Threads ELSE {}]
    /\ current = [c \in Cpus |-> "idle"]

Next ==
    \/ \E c \in Cpus : Dispatch(c)
    \/ \E dst \in Cpus, src \in Cpus : Steal(dst, src)
    \/ \E c \in Cpus : YieldBack(c)

Spec ==
    /\ Init
    /\ [][Next]_vars
    /\ \A c \in Cpus : WF_vars(Dispatch(c))
    /\ \A c \in Cpus : WF_vars(YieldBack(c))
    /\ \A c \in Cpus, t \in Threads : SF_vars(
        t \in queue[c] /\ current[c] = "idle" /\ Dispatch(c) /\ current'[c] = t)

EveryQueuedEventuallyRuns ==
    \A t \in Threads : []((\E c \in Cpus : t \in queue[c]) => <>(\E c \in Cpus : current[c] = t))

=============================================================================
