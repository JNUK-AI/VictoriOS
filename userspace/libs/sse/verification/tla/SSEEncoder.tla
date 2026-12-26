----------------------------- MODULE SSEEncoder -----------------------------
(*
 * Standalone formal specification for the reusable lib/sse outbound encoder.
 * Scoped strictly to Herald requirements: REQ-003, REQ-010, REQ-011.
 * Covers library requirements: SSE-001, SSE-002, SSE-003.
 *
 * Normative references:
 *   - WHATWG HTML Living Standard §9.2.6 (text/event-stream framing)
 *   - OpenAI Chat Completions Streaming API (final_chunk + data: [DONE]\n\n)
 *   - RFC 9112 §6 (irreversible post-commit streaming boundary)
 *)
EXTENDS Naturals, Sequences, TLC

CONSTANT MaxChunks

States == {"Open", "Finalized", "Closed"}
FrameKinds == {"chunk", "final_chunk", "done"}

VARIABLES
    state,
    frames,
    done_emitted

vars == <<state, frames, done_emitted>>

Init ==
    /\ state = "Open"
    /\ frames = <<>>
    /\ done_emitted = FALSE

EmitChunk ==
    /\ state = "Open"
    /\ Len(frames) < MaxChunks
    /\ frames' = Append(frames, "chunk")
    /\ UNCHANGED <<state, done_emitted>>

EmitFinalChunk ==
    /\ state = "Open"
    /\ frames' = Append(frames, "final_chunk")
    /\ state' = "Finalized"
    /\ UNCHANGED <<done_emitted>>

EmitDone ==
    /\ state = "Finalized"
    /\ frames' = Append(frames, "done")
    /\ done_emitted' = TRUE
    /\ state' = "Closed"

FinishAtomic ==
    /\ state = "Open"
    /\ frames' = Append(Append(frames, "final_chunk"), "done")
    /\ done_emitted' = TRUE
    /\ state' = "Closed"

StutterClosed ==
    /\ state = "Closed"
    /\ UNCHANGED vars

Next ==
    \/ EmitChunk
    \/ EmitFinalChunk
    \/ EmitDone
    \/ FinishAtomic
    \/ StutterClosed

Spec ==
    Init /\ [][Next]_vars
    /\ WF_vars(EmitFinalChunk)
    /\ WF_vars(EmitDone)
    /\ WF_vars(FinishAtomic)

(* -------------------- Safety Invariants -------------------- *)

TypeOK ==
    /\ state \in States
    /\ \A i \in 1..Len(frames) : frames[i] \in FrameKinds
    /\ done_emitted \in BOOLEAN

DoneOnlyLastInv ==
    \A i \in 1..Len(frames) :
        frames[i] = "done" =>
            /\ i = Len(frames)
            /\ i > 1
            /\ frames[i - 1] = "final_chunk"

NoChunkAfterFinalInv ==
    \A i \in 1..Len(frames) :
        frames[i] = "final_chunk" =>
            \A j \in (i + 1)..Len(frames) :
                frames[j] = "done"

ClosedImpliesDoneInv ==
    state = "Closed" =>
        /\ done_emitted
        /\ Len(frames) >= 2
        /\ frames[Len(frames) - 1] = "final_chunk"
        /\ frames[Len(frames)] = "done"

DoneImpliesClosedInv ==
    done_emitted => state = "Closed"

(* -------------------- Temporal Properties -------------------- *)

EventuallyClosed ==
    <>(state = "Closed" /\ done_emitted)

=============================================================================
