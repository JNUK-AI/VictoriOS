----------------------------- MODULE JsonCodec ------------------------------
(*
 * Standalone formal specification for the reusable lib/json codec and validator.
 * Scoped strictly to Herald requirements:
 *   REQ-001, REQ-002, REQ-004, REQ-005, REQ-006, REQ-010, REQ-011.
 * Covers library requirements: JSON-001, JSON-002, JSON-003.
 *
 * Normative references:
 *   - RFC 8259 (JSON grammar, strings, numbers, bounded nesting depth)
 *   - JSON Schema Draft-07 (Herald 13-keyword subset)
 *)
EXTENDS Naturals, TLC

CONSTANT MaxDepth

Phases == {"Init", "Parsing", "Validating", "Serializing", "Done"}
Outcomes == {"Pending", "Accepted", "ParseError", "ValidationError", "SerializeError"}

VARIABLES
    phase,
    depth,
    syntax_ok,
    trailing_tokens,
    schema_ok,
    single_line_ok,
    outcome

vars == <<phase, depth, syntax_ok, trailing_tokens, schema_ok, single_line_ok, outcome>>

Init ==
    /\ phase = "Init"
    /\ depth = 0
    /\ syntax_ok \in BOOLEAN
    /\ trailing_tokens \in BOOLEAN
    /\ schema_ok \in BOOLEAN
    /\ single_line_ok \in BOOLEAN
    /\ outcome = "Pending"

StartParse ==
    /\ phase = "Init"
    /\ phase' = "Parsing"
    /\ UNCHANGED <<depth, syntax_ok, trailing_tokens, schema_ok, single_line_ok, outcome>>

ParseStepNested ==
    /\ phase = "Parsing"
    /\ depth < MaxDepth
    /\ depth' = depth + 1
    /\ UNCHANGED <<phase, syntax_ok, trailing_tokens, schema_ok, single_line_ok, outcome>>

ParseDepthExceeded ==
    /\ phase = "Parsing"
    /\ depth = MaxDepth
    /\ phase' = "Done"
    /\ outcome' = "ParseError"
    /\ UNCHANGED <<depth, syntax_ok, trailing_tokens, schema_ok, single_line_ok>>

ParseFail ==
    /\ phase = "Parsing"
    /\ (~syntax_ok \/ trailing_tokens)
    /\ phase' = "Done"
    /\ outcome' = "ParseError"
    /\ UNCHANGED <<depth, syntax_ok, trailing_tokens, schema_ok, single_line_ok>>

ParseSucceed ==
    /\ phase = "Parsing"
    /\ syntax_ok
    /\ ~trailing_tokens
    /\ depth <= MaxDepth
    /\ phase' = "Validating"
    /\ UNCHANGED <<depth, syntax_ok, trailing_tokens, schema_ok, single_line_ok, outcome>>

ValidateFail ==
    /\ phase = "Validating"
    /\ ~schema_ok
    /\ phase' = "Done"
    /\ outcome' = "ValidationError"
    /\ UNCHANGED <<depth, syntax_ok, trailing_tokens, schema_ok, single_line_ok>>

ValidateSucceed ==
    /\ phase = "Validating"
    /\ schema_ok
    /\ phase' = "Serializing"
    /\ UNCHANGED <<depth, syntax_ok, trailing_tokens, schema_ok, single_line_ok, outcome>>

SerializeFail ==
    /\ phase = "Serializing"
    /\ ~single_line_ok
    /\ phase' = "Done"
    /\ outcome' = "SerializeError"
    /\ UNCHANGED <<depth, syntax_ok, trailing_tokens, schema_ok, single_line_ok>>

SerializeSucceed ==
    /\ phase = "Serializing"
    /\ single_line_ok
    /\ phase' = "Done"
    /\ outcome' = "Accepted"
    /\ UNCHANGED <<depth, syntax_ok, trailing_tokens, schema_ok, single_line_ok>>

StutterDone ==
    /\ phase = "Done"
    /\ UNCHANGED vars

Next ==
    \/ StartParse
    \/ ParseStepNested
    \/ ParseDepthExceeded
    \/ ParseFail
    \/ ParseSucceed
    \/ ValidateFail
    \/ ValidateSucceed
    \/ SerializeFail
    \/ SerializeSucceed
    \/ StutterDone

Spec ==
    Init /\ [][Next]_vars
    /\ WF_vars(StartParse)
    /\ WF_vars(ParseDepthExceeded)
    /\ WF_vars(ParseFail)
    /\ WF_vars(ParseSucceed)
    /\ WF_vars(ValidateFail)
    /\ WF_vars(ValidateSucceed)
    /\ WF_vars(SerializeFail)
    /\ WF_vars(SerializeSucceed)

(* -------------------- Safety Invariants -------------------- *)

TypeOK ==
    /\ phase \in Phases
    /\ depth \in 0..MaxDepth
    /\ syntax_ok \in BOOLEAN
    /\ trailing_tokens \in BOOLEAN
    /\ schema_ok \in BOOLEAN
    /\ single_line_ok \in BOOLEAN
    /\ outcome \in Outcomes

DepthBoundedInv ==
    depth <= MaxDepth

(* JSON-001. Syntax errors cannot reach schema checks or serialisation. *)
ParseIsolationInv ==
    (~syntax_ok \/ trailing_tokens) =>
        /\ phase \notin {"Validating", "Serializing"}
        /\ (phase = "Done" => outcome = "ParseError")

AcceptedSoundnessInv ==
    outcome = "Accepted" =>
        /\ syntax_ok
        /\ ~trailing_tokens
        /\ schema_ok
        /\ single_line_ok
        /\ depth <= MaxDepth

TerminalOutcomeInv ==
    (phase = "Done") <=> (outcome # "Pending")

(* -------------------- Temporal Properties -------------------- *)

AlwaysTerminates ==
    <>(phase = "Done" /\ outcome # "Pending")

=============================================================================
