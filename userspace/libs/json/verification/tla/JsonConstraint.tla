--------------------------- MODULE JsonConstraint ---------------------------
(*
 * Standalone formal specification for token-level constrained JSON decoding
 * in lib/json (JsonConstraint).
 * Scoped strictly to Herald requirements:
 *   REQ-010, REQ-011, REQ-015.
 * Covers library requirement: JSON-005.
 *
 * Normative references:
 *   - RFC 8259 (JSON grammar, bounded nesting depth)
 *   - JSON Schema Draft-07 (draft-handrews-json-schema-01)
 *)
EXTENDS Naturals, TLC

CONSTANTS MaxDepth, MaxTokens

PdaPhases == {"Active", "Complete", "Dead"}

VARIABLES
    pda_phase,
    depth,
    tokens_emitted,
    eos_emitted,
    syntax_valid,
    schema_valid

vars == <<pda_phase, depth, tokens_emitted, eos_emitted, syntax_valid, schema_valid>>

Init ==
    /\ pda_phase = "Active"
    /\ depth = 0
    /\ tokens_emitted = 0
    /\ eos_emitted = FALSE
    /\ syntax_valid = FALSE
    /\ schema_valid = FALSE

FeedPush ==
    /\ pda_phase = "Active"
    /\ ~eos_emitted
    /\ tokens_emitted < MaxTokens
    /\ depth < MaxDepth
    /\ depth' = depth + 1
    /\ tokens_emitted' = tokens_emitted + 1
    /\ UNCHANGED <<pda_phase, eos_emitted, syntax_valid, schema_valid>>

FeedStay ==
    /\ pda_phase = "Active"
    /\ ~eos_emitted
    /\ tokens_emitted < MaxTokens
    /\ tokens_emitted' = tokens_emitted + 1
    /\ UNCHANGED <<pda_phase, depth, eos_emitted, syntax_valid, schema_valid>>

FeedPop ==
    /\ pda_phase = "Active"
    /\ ~eos_emitted
    /\ tokens_emitted < MaxTokens
    /\ depth > 0
    /\ depth' = depth - 1
    /\ tokens_emitted' = tokens_emitted + 1
    /\ UNCHANGED <<pda_phase, eos_emitted, syntax_valid, schema_valid>>

FeedComplete ==
    /\ pda_phase = "Active"
    /\ ~eos_emitted
    /\ tokens_emitted < MaxTokens
    /\ depth = 0
    /\ pda_phase' = "Complete"
    /\ tokens_emitted' = tokens_emitted + 1
    /\ syntax_valid' = TRUE
    /\ schema_valid' = TRUE
    /\ UNCHANGED <<depth, eos_emitted>>

EmitEos ==
    /\ pda_phase = "Complete"
    /\ ~eos_emitted
    /\ eos_emitted' = TRUE
    /\ UNCHANGED <<pda_phase, depth, tokens_emitted, syntax_valid, schema_valid>>

StutterDone ==
    /\ (eos_emitted \/ tokens_emitted = MaxTokens)
    /\ UNCHANGED vars

Next ==
    \/ FeedPush
    \/ FeedStay
    \/ FeedPop
    \/ FeedComplete
    \/ EmitEos
    \/ StutterDone

Spec ==
    Init /\ [][Next]_vars
    /\ WF_vars(FeedStay)
    /\ WF_vars(FeedPop)
    /\ WF_vars(FeedComplete)
    /\ WF_vars(EmitEos)

(* -------------------- Safety Invariants -------------------- *)

TypeOK ==
    /\ pda_phase \in PdaPhases
    /\ depth \in 0..MaxDepth
    /\ tokens_emitted \in 0..MaxTokens
    /\ eos_emitted \in BOOLEAN
    /\ syntax_valid \in BOOLEAN
    /\ schema_valid \in BOOLEAN

DepthBoundedInv ==
    depth <= MaxDepth

NeverDeadWhileMaskedInv ==
    pda_phase # "Dead"

EosSoundnessInv ==
    eos_emitted =>
        /\ pda_phase = "Complete"
        /\ depth = 0
        /\ syntax_valid
        /\ schema_valid

(* -------------------- Temporal Properties -------------------- *)

AlwaysTerminates ==
    <>(eos_emitted \/ tokens_emitted = MaxTokens)

=============================================================================
