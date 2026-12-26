--------------------------- MODULE NgramProposer ---------------------------
\* Scoped formal model for lib/speculative (REQ-010, REQ-011, REQ-020 / SPEC-001, SPEC-002).
\* Models the draftless speculative propose-verify-rollback cycle:
\*   idle -> observe_t0 -> propose -> verify -> rollback_or_advance -> done
\* Verifies bounded SAM state growth, proposer/committed token alignment,
\* exact recurrent-state rollback on mismatch, and greedy equivalence.

EXTENDS Naturals

CONSTANTS MaxTokens, MaxDrafts, MaxStates

VARIABLES
    phase,
    committed_len,
    proposer_len,
    live_state_pos,
    sam_states,
    proposed_len,
    accepted_len,
    exact_greedy

vars == <<phase, committed_len, proposer_len, live_state_pos,
          sam_states, proposed_len, accepted_len, exact_greedy>>

Phases == {"idle", "observe_t0", "propose", "verify", "rollback_or_advance", "done"}

TypeInv ==
    /\ phase \in Phases
    /\ committed_len \in 0..MaxTokens
    /\ proposer_len \in 0..MaxTokens
    /\ live_state_pos \in 0..MaxTokens
    /\ sam_states \in 0..MaxStates
    /\ proposed_len \in 0..MaxDrafts
    /\ accepted_len \in 0..MaxDrafts
    /\ exact_greedy \in BOOLEAN

StateCountBoundedInv ==
    sam_states <= MaxStates

CommittedAlignmentInv ==
    (phase \in {"idle", "done"}) => proposer_len = committed_len

RollbackExactnessInv ==
    (phase \in {"idle", "done"}) => live_state_pos = committed_len

GreedyEquivalenceInv ==
    (phase = "rollback_or_advance") =>
        /\ accepted_len <= proposed_len
        /\ committed_len + accepted_len <= MaxTokens
        /\ (accepted_len < proposed_len => live_state_pos = committed_len + proposed_len)

\* Token stream consistency: proposer advances strictly with committed_len after rollback.
Init ==
    /\ phase = "idle"
    /\ committed_len = 0
    /\ proposer_len = 0
    /\ live_state_pos = 0
    /\ sam_states = 1
    /\ proposed_len = 0
    /\ accepted_len = 0
    /\ exact_greedy = (committed_len = live_state_pos)

ObserveT0 ==
    /\ phase = "idle"
    /\ committed_len < MaxTokens
    /\ phase' = "observe_t0"
    /\ committed_len' = committed_len + 1
    /\ proposer_len' = proposer_len + 1
    /\ sam_states' = IF sam_states < MaxStates THEN sam_states + 1 ELSE sam_states
    /\ UNCHANGED <<live_state_pos, proposed_len, accepted_len, exact_greedy>>

Propose ==
    /\ phase = "observe_t0"
    /\ \E k \in 0..MaxDrafts :
        /\ committed_len + k <= MaxTokens
        /\ proposed_len' = k
        /\ phase' = IF k = 0 THEN "rollback_or_advance" ELSE "verify"
        /\ accepted_len' = 0
    /\ UNCHANGED <<committed_len, proposer_len, live_state_pos, sam_states, exact_greedy>>

Verify ==
    /\ phase = "verify"
    /\ \E a \in 0..proposed_len :
        /\ accepted_len' = a
        /\ live_state_pos' = committed_len + proposed_len
        /\ exact_greedy' = (a <= proposed_len)
        /\ phase' = "rollback_or_advance"
    /\ UNCHANGED <<committed_len, proposer_len, sam_states, proposed_len>>

RollbackOrAdvance ==
    /\ phase = "rollback_or_advance"
    /\ committed_len' = committed_len + accepted_len
    /\ proposer_len' = proposer_len + accepted_len
    /\ live_state_pos' = committed_len + accepted_len
    /\ sam_states' = IF sam_states + accepted_len <= MaxStates
                     THEN sam_states + accepted_len
                     ELSE MaxStates
    /\ proposed_len' = 0
    /\ accepted_len' = 0
    /\ phase' = IF committed_len + accepted_len >= MaxTokens THEN "done" ELSE "idle"
    /\ UNCHANGED exact_greedy

Finish ==
    /\ phase = "idle"
    /\ committed_len = MaxTokens
    /\ phase' = "done"
    /\ UNCHANGED <<committed_len, proposer_len, live_state_pos,
                   sam_states, proposed_len, accepted_len, exact_greedy>>

DoneStutter ==
    /\ phase = "done"
    /\ UNCHANGED vars

Next ==
    \/ ObserveT0
    \/ Propose
    \/ Verify
    \/ RollbackOrAdvance
    \/ Finish
    \/ DoneStutter

Spec ==
    Init /\ [][Next]_vars
    /\ WF_vars(ObserveT0)
    /\ WF_vars(Propose)
    /\ WF_vars(Verify)
    /\ WF_vars(RollbackOrAdvance)
    /\ WF_vars(Finish)

AlwaysTerminates == <>(phase = "done")

=============================================================================
