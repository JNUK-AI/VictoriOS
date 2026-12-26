--------------------------- MODULE FutexLiveness ----------------------------
EXTENDS Naturals

(*
 * Refinement mapping to production C++ (kernel/KernelIpc.cpp):
 *   UserReadZero    -> userspace observes *uaddr == 0 before syscall
 *   KernelFutexWait -> kernel checks *uaddr == 0 under ipcLock (L3) -> schedLock (L4)
 *   UserStoreOne    -> waker stores *uaddr = 1 in userspace and enters wake syscall
 *   KernelFutexWake -> kernel wakes blocked waiter under ipcLock -> schedLock
 *)

VARIABLES word, waiter, wakePending

vars == <<word, waiter, wakePending>>

TypeOK ==
    /\ word \in {0, 1}
    /\ waiter \in {"running", "preparing", "blocked"}
    /\ wakePending \in BOOLEAN

UserReadZero ==
    /\ waiter = "running"
    /\ word = 0
    /\ waiter' = "preparing"
    /\ UNCHANGED <<word, wakePending>>

KernelFutexWait ==
    /\ waiter = "preparing"
    /\ IF word = 0
       THEN waiter' = "blocked"
       ELSE waiter' = "running"
    /\ UNCHANGED <<word, wakePending>>

UserStoreOne ==
    /\ word = 0
    /\ word' = 1
    /\ wakePending' = TRUE
    /\ UNCHANGED waiter

KernelFutexWake ==
    /\ wakePending
    /\ wakePending' = FALSE
    /\ waiter' = IF waiter = "blocked" THEN "running" ELSE waiter
    /\ UNCHANGED word

ResetWord ==
    /\ waiter = "running"
    /\ word = 1
    /\ ~wakePending
    /\ word' = 0
    /\ UNCHANGED <<waiter, wakePending>>

Init ==
    /\ word = 0
    /\ waiter = "running"
    /\ wakePending = FALSE

Next ==
    \/ UserReadZero
    \/ KernelFutexWait
    \/ UserStoreOne
    \/ KernelFutexWake
    \/ ResetWord

Spec ==
    /\ Init
    /\ [][Next]_vars
    /\ WF_vars(KernelFutexWake)
    /\ WF_vars(UserStoreOne)

NoLostWakeup ==
    (waiter = "blocked" /\ word = 1) => wakePending

WaiterEventuallyWoken ==
    [](waiter = "blocked" => <>(waiter = "running"))

=============================================================================
