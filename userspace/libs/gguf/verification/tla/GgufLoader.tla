---------------------------- MODULE GgufLoader ------------------------------
(*
 * Standalone formal specification for the reusable lib/gguf v3 file loader.
 * Scoped strictly to Herald requirements: REQ-009, REQ-010, REQ-011.
 * Covers library requirements: GGUF-001, GGUF-002, GGUF-003.
 *
 * Normative references:
 *   - GGUF v3 specification (header, metadata KV, tensor bounds safety)
 *   - POSIX.1-2017 (mmap / munmap RAII lifecycle)
 *)
EXTENDS Naturals, TLC

CONSTANT MaxTensors

Phases == {"Init", "Mapped", "ParsedHeader", "CheckingTensors", "Ready", "Closed"}
Outcomes == {"Pending", "Loaded", "Error"}

VARIABLES
    phase,
    mapped,
    magic_ok,
    version_ok,
    metadata_ok,
    tensors_checked,
    bounds_ok,
    outcome

vars == <<phase, mapped, magic_ok, version_ok, metadata_ok, tensors_checked, bounds_ok, outcome>>

Init ==
    /\ phase = "Init"
    /\ mapped = FALSE
    /\ magic_ok \in BOOLEAN
    /\ version_ok \in BOOLEAN
    /\ metadata_ok \in BOOLEAN
    /\ tensors_checked = 0
    /\ bounds_ok \in BOOLEAN
    /\ outcome = "Pending"

MapFile ==
    /\ phase = "Init"
    /\ mapped' = TRUE
    /\ phase' = "Mapped"
    /\ UNCHANGED <<magic_ok, version_ok, metadata_ok, tensors_checked, bounds_ok, outcome>>

MapFail ==
    /\ phase = "Init"
    /\ phase' = "Closed"
    /\ outcome' = "Error"
    /\ UNCHANGED <<mapped, magic_ok, version_ok, metadata_ok, tensors_checked, bounds_ok>>

ParseHeaderFail ==
    /\ phase = "Mapped"
    /\ ~(magic_ok /\ version_ok /\ metadata_ok)
    /\ mapped' = FALSE
    /\ phase' = "Closed"
    /\ outcome' = "Error"
    /\ UNCHANGED <<magic_ok, version_ok, metadata_ok, tensors_checked, bounds_ok>>

ParseHeaderOk ==
    /\ phase = "Mapped"
    /\ magic_ok
    /\ version_ok
    /\ metadata_ok
    /\ phase' = "ParsedHeader"
    /\ UNCHANGED <<mapped, magic_ok, version_ok, metadata_ok, tensors_checked, bounds_ok, outcome>>

StartTensorCheck ==
    /\ phase = "ParsedHeader"
    /\ phase' = "CheckingTensors"
    /\ UNCHANGED <<mapped, magic_ok, version_ok, metadata_ok, tensors_checked, bounds_ok, outcome>>

CheckTensorStep ==
    /\ phase = "CheckingTensors"
    /\ tensors_checked < MaxTensors
    /\ bounds_ok
    /\ tensors_checked' = tensors_checked + 1
    /\ UNCHANGED <<phase, mapped, magic_ok, version_ok, metadata_ok, bounds_ok, outcome>>

CheckTensorFail ==
    /\ phase = "CheckingTensors"
    /\ ~bounds_ok
    /\ mapped' = FALSE
    /\ phase' = "Closed"
    /\ outcome' = "Error"
    /\ UNCHANGED <<magic_ok, version_ok, metadata_ok, tensors_checked, bounds_ok>>

CheckTensorsDone ==
    /\ phase = "CheckingTensors"
    /\ tensors_checked = MaxTensors
    /\ bounds_ok
    /\ phase' = "Ready"
    /\ outcome' = "Loaded"
    /\ UNCHANGED <<mapped, magic_ok, version_ok, metadata_ok, tensors_checked, bounds_ok>>

UnmapAndClose ==
    /\ phase = "Ready"
    /\ mapped' = FALSE
    /\ phase' = "Closed"
    /\ UNCHANGED <<magic_ok, version_ok, metadata_ok, tensors_checked, bounds_ok, outcome>>

StutterClosed ==
    /\ phase = "Closed"
    /\ UNCHANGED vars

Next ==
    \/ MapFile
    \/ MapFail
    \/ ParseHeaderFail
    \/ ParseHeaderOk
    \/ StartTensorCheck
    \/ CheckTensorStep
    \/ CheckTensorFail
    \/ CheckTensorsDone
    \/ UnmapAndClose
    \/ StutterClosed

Spec ==
    Init /\ [][Next]_vars
    /\ WF_vars(MapFile)
    /\ WF_vars(MapFail)
    /\ WF_vars(ParseHeaderFail)
    /\ WF_vars(ParseHeaderOk)
    /\ WF_vars(StartTensorCheck)
    /\ WF_vars(CheckTensorStep)
    /\ WF_vars(CheckTensorFail)
    /\ WF_vars(CheckTensorsDone)
    /\ WF_vars(UnmapAndClose)

(* -------------------- Safety Invariants -------------------- *)

TypeOK ==
    /\ phase \in Phases
    /\ mapped \in BOOLEAN
    /\ magic_ok \in BOOLEAN
    /\ version_ok \in BOOLEAN
    /\ metadata_ok \in BOOLEAN
    /\ tensors_checked \in 0..MaxTensors
    /\ bounds_ok \in BOOLEAN
    /\ outcome \in Outcomes

ClosedUnmappedInv ==
    phase = "Closed" => ~mapped

LoadedSoundnessInv ==
    outcome = "Loaded" =>
        /\ magic_ok
        /\ version_ok
        /\ metadata_ok
        /\ bounds_ok
        /\ tensors_checked = MaxTensors

ReadyMappedInv ==
    phase = "Ready" => mapped

(* -------------------- Temporal Properties -------------------- *)

AlwaysClosesCleanly ==
    <>(phase = "Closed" /\ ~mapped /\ outcome # "Pending")

=============================================================================
