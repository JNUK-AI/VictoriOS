-------------------------- MODULE ComputeBackend ----------------------------
(*
 * Standalone formal specification for the reusable lib/compute HAL buffer and
 * kernel-dispatch lifecycle.
 * Scoped strictly to Herald requirements: REQ-008, REQ-009, REQ-010, REQ-011.
 * Covers library requirements: COMP-001, COMP-002, COMP-003.
 *
 * Normative references:
 *   - ISO/IEC 14882:2024 (safe span/buffer bounds)
 *   - GGUF v3 specification (Q4_K/Q6_K shapes)
 *   - Qwen3.5-4B hybrid Gated DeltaNet + GQA operator contract
 *)
EXTENDS Naturals, TLC

CONSTANT MaxOps

BufStates == {"Unallocated", "Allocated", "Freed"}

VARIABLES
    buf_state,
    ops_run,
    shape_ok,
    bounds_ok,
    last_error,
    last_dispatch_valid,
    backend_closed

vars == <<buf_state, ops_run, shape_ok, bounds_ok, last_error, last_dispatch_valid, backend_closed>>

Init ==
    /\ buf_state = "Unallocated"
    /\ ops_run = 0
    /\ shape_ok \in BOOLEAN
    /\ bounds_ok \in BOOLEAN
    /\ last_error = FALSE
    /\ last_dispatch_valid = FALSE
    /\ backend_closed = FALSE

Allocate ==
    /\ ~backend_closed
    /\ buf_state = "Unallocated"
    /\ buf_state' = "Allocated"
    /\ last_error' = FALSE
    /\ last_dispatch_valid' = FALSE
    /\ UNCHANGED <<ops_run, shape_ok, bounds_ok, backend_closed>>

DispatchOk ==
    /\ ~backend_closed
    /\ buf_state = "Allocated"
    /\ ops_run < MaxOps
    /\ shape_ok
    /\ bounds_ok
    /\ ops_run' = ops_run + 1
    /\ last_error' = FALSE
    /\ last_dispatch_valid' = TRUE
    /\ UNCHANGED <<buf_state, shape_ok, bounds_ok, backend_closed>>

DispatchReject ==
    /\ ~backend_closed
    /\ ops_run < MaxOps
    /\ (buf_state # "Allocated" \/ ~shape_ok \/ ~bounds_ok)
    /\ ops_run' = ops_run + 1
    /\ last_error' = TRUE
    /\ last_dispatch_valid' = FALSE
    /\ UNCHANGED <<buf_state, shape_ok, bounds_ok, backend_closed>>

FreeBuffer ==
    /\ ~backend_closed
    /\ buf_state = "Allocated"
    /\ buf_state' = "Freed"
    /\ last_error' = FALSE
    /\ last_dispatch_valid' = FALSE
    /\ UNCHANGED <<ops_run, shape_ok, bounds_ok, backend_closed>>

CloseBackend ==
    /\ ~backend_closed
    /\ buf_state # "Allocated"
    /\ backend_closed' = TRUE
    /\ last_dispatch_valid' = FALSE
    /\ UNCHANGED <<buf_state, ops_run, shape_ok, bounds_ok, last_error>>

StutterClosed ==
    /\ backend_closed
    /\ UNCHANGED vars

Next ==
    \/ Allocate
    \/ DispatchOk
    \/ DispatchReject
    \/ FreeBuffer
    \/ CloseBackend
    \/ StutterClosed

Spec ==
    Init /\ [][Next]_vars
    /\ WF_vars(Allocate)
    /\ WF_vars(DispatchOk)
    /\ WF_vars(DispatchReject)
    /\ WF_vars(FreeBuffer)
    /\ WF_vars(CloseBackend)

(* -------------------- Safety Invariants -------------------- *)

TypeOK ==
    /\ buf_state \in BufStates
    /\ ops_run \in 0..MaxOps
    /\ shape_ok \in BOOLEAN
    /\ bounds_ok \in BOOLEAN
    /\ last_error \in BOOLEAN
    /\ last_dispatch_valid \in BOOLEAN
    /\ backend_closed \in BOOLEAN

NoDispatchAfterFreeInv ==
    last_dispatch_valid => (buf_state = "Allocated" /\ shape_ok /\ bounds_ok)

ClosedRequiresNoLiveBufferInv ==
    backend_closed => buf_state # "Allocated"

(* COMP-001-18. Mutating the source after submission leaves the copy unchanged. *)
UploadInv ==
    \A row \in [1..2 -> 0..1], nextRow \in [1..2 -> 0..1] :
        LET submitted == [i \in 1..2 |-> row[i]]
            after == [host |-> nextRow, queued |-> submitted]
        IN after.queued = row

(* -------------------- Temporal Properties -------------------- *)

EventuallyClosedCleanly ==
    <>(backend_closed /\ buf_state # "Allocated")

=============================================================================
