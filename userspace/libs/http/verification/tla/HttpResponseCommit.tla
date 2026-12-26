------------------------ MODULE HttpResponseCommit --------------------------
(*
 * Standalone formal specification for lib/http ResponseWriter header commit.
 * Scoped strictly to Herald requirements:
 *   REQ-001, REQ-003, REQ-004, REQ-010, REQ-011, REQ-017.
 * Covers library requirements: HTTP-001, HTTP-002, HTTP-003, HTTP-005.
 *
 * Normative references:
 *   - RFC 9112 §6 (irreversible response header commitment)
 *   - RFC 9110 §15 (HTTP status codes)
 *)
EXTENDS Naturals, TLC

CONSTANT MaxWrites

WriterStates == {"Open", "Committed", "Closed"}
ValidStatuses == {200, 204, 400, 401, 404, 405, 429, 500}

VARIABLES
    writer_state,
    status,
    headers_committed,
    is_stream,
    writes_done

vars == <<writer_state, status, headers_committed, is_stream, writes_done>>

Init ==
    /\ writer_state = "Open"
    /\ status = 0
    /\ headers_committed = FALSE
    /\ is_stream = FALSE
    /\ writes_done = 0

WriteCompleteResponse ==
    /\ writer_state = "Open"
    /\ \E s \in ValidStatuses :
        status' = s
    /\ headers_committed' = TRUE
    /\ is_stream' = FALSE
    /\ writer_state' = "Closed"
    /\ UNCHANGED <<writes_done>>

CommitStreamHeaders ==
    /\ writer_state = "Open"
    /\ status' = 200
    /\ headers_committed' = TRUE
    /\ is_stream' = TRUE
    /\ writer_state' = "Committed"
    /\ UNCHANGED <<writes_done>>

WriteStreamBody ==
    /\ writer_state = "Committed"
    /\ writes_done < MaxWrites
    /\ writes_done' = writes_done + 1
    /\ UNCHANGED <<writer_state, status, headers_committed, is_stream>>

CloseStream ==
    /\ writer_state = "Committed"
    /\ writer_state' = "Closed"
    /\ UNCHANGED <<status, headers_committed, is_stream, writes_done>>

StutterClosed ==
    /\ writer_state = "Closed"
    /\ UNCHANGED vars

Next ==
    \/ WriteCompleteResponse
    \/ CommitStreamHeaders
    \/ WriteStreamBody
    \/ CloseStream
    \/ StutterClosed

Spec ==
    Init /\ [][Next]_vars
    /\ WF_vars(WriteCompleteResponse)
    /\ WF_vars(CommitStreamHeaders)
    /\ WF_vars(CloseStream)

(* -------------------- Safety Invariants -------------------- *)

TypeOK ==
    /\ writer_state \in WriterStates
    /\ status \in ({0} \cup ValidStatuses)
    /\ headers_committed \in BOOLEAN
    /\ is_stream \in BOOLEAN
    /\ writes_done \in 0..MaxWrites

StreamAlways200Inv ==
    is_stream => status = 200

ClosedImpliesCommittedInv ==
    writer_state = "Closed" => headers_committed

OpenHasNoHeadersInv ==
    writer_state = "Open" => ~headers_committed

(* -------------------- Temporal Properties -------------------- *)

EventuallyClosed ==
    <>(writer_state = "Closed" /\ headers_committed)

HeaderStatusImmutable ==
    [][headers_committed => (headers_committed' /\ status' = status)]_vars

=============================================================================
