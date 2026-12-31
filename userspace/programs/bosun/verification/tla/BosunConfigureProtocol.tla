---------------------- MODULE BosunConfigureProtocol ----------------------
EXTENDS Naturals

VARIABLES state, confirmed, etcWritten

Init ==
    /\ state = "Proposed"
    /\ confirmed = FALSE
    /\ etcWritten = FALSE

VerifyProposal ==
    /\ state = "Proposed"
    /\ state' = "Verified"
    /\ UNCHANGED <<confirmed, etcWritten>>

RejectProposal ==
    /\ state \in {"Proposed", "Verified"}
    /\ state' = "Rejected"
    /\ confirmed' = FALSE
    /\ etcWritten' = FALSE

OperatorConfirm ==
    /\ state = "Verified"
    /\ state' = "Confirmed"
    /\ confirmed' = TRUE
    /\ UNCHANGED etcWritten

ApplyConfig ==
    /\ state = "Confirmed"
    /\ confirmed = TRUE
    /\ etcWritten' = TRUE
    /\ UNCHANGED <<state, confirmed>>

Stutter ==
    /\ state \in {"Confirmed", "Rejected"}
    /\ UNCHANGED <<state, confirmed, etcWritten>>

Next == VerifyProposal \/ RejectProposal \/ OperatorConfirm \/ ApplyConfig \/ Stutter

ConfirmBeforeWrite ==
    etcWritten => (confirmed = TRUE /\ state = "Confirmed")

TypeOK ==
    /\ state \in {"Proposed", "Verified", "Confirmed", "Rejected"}
    /\ confirmed \in BOOLEAN
    /\ etcWritten \in BOOLEAN
=============================================================================
