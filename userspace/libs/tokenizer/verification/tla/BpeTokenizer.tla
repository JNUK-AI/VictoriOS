--------------------------- MODULE BpeTokenizer ---------------------------
\* Scoped formal model for lib/tokenizer (REQ-009, REQ-010, REQ-011 / TOK-001..TOK-003).
\* Models a concrete finite sequence of special and ordinary symbols, BPE merge
\* reduction preserving special-token boundaries, valid vocab token ID emission,
\* and lossless round-trip decoding.

EXTENDS Naturals, Sequences

CONSTANTS MaxSymbols, VocabSize

VARIABLES phase, seq, encoded_len, decoded_len, special_count_init, special_count_now

vars == <<phase, seq, encoded_len, decoded_len, special_count_init, special_count_now>>

Phases == {"idle", "merging", "encoded", "decoded"}
\* Symbol kinds: 0 = ordinary byte token, 1 = protected special token.
Symbols == {0, 1}

CountSpecial(s) ==
    LET F[i \in 0..Len(s)] ==
        IF i = 0 THEN 0
        ELSE F[i - 1] + (IF s[i] = 1 THEN 1 ELSE 0)
    IN F[Len(s)]

TypeInv ==
    /\ phase \in Phases
    /\ seq \in Seq(Symbols)
    /\ Len(seq) <= MaxSymbols
    /\ encoded_len \in 0..VocabSize
    /\ decoded_len \in 0..MaxSymbols
    /\ special_count_init \in 0..MaxSymbols
    /\ special_count_now \in 0..MaxSymbols

SpecialTokenPreservedInv ==
    special_count_now = special_count_init /\ CountSpecial(seq) = special_count_init

ValidTokenIdsInv ==
    (phase \in {"encoded", "decoded"}) => (encoded_len >= 1 /\ encoded_len <= VocabSize /\ encoded_len <= MaxSymbols)

RoundTripLosslessInv ==
    (phase = "decoded") => (decoded_len = encoded_len /\ CountSpecial(seq) = special_count_init)

Init ==
    /\ phase = "idle"
    /\ seq \in [1..MaxSymbols -> Symbols]
    /\ encoded_len = 0
    /\ decoded_len = 0
    /\ special_count_init = CountSpecial(seq)
    /\ special_count_now = CountSpecial(seq)

StartEncode ==
    /\ phase = "idle"
    /\ phase' = "merging"
    /\ UNCHANGED <<seq, encoded_len, decoded_len, special_count_init, special_count_now>>

DirectVocabHit ==
    /\ phase = "idle"
    /\ Len(seq) <= VocabSize
    /\ phase' = "encoded"
    /\ encoded_len' = Len(seq)
    /\ UNCHANGED <<seq, decoded_len, special_count_init, special_count_now>>

\* Merge two adjacent ordinary (non-special) symbols so special boundaries stay intact.
MergeStep ==
    /\ phase = "merging"
    /\ \E i \in 1..(Len(seq) - 1) :
        /\ seq[i] = 0
        /\ seq[i + 1] = 0
        /\ seq' = SubSeq(seq, 1, i - 1) \o <<0>> \o SubSeq(seq, i + 2, Len(seq))
        /\ special_count_now' = CountSpecial(seq')
    /\ UNCHANGED <<phase, encoded_len, decoded_len, special_count_init>>

FinishEncode ==
    /\ phase = "merging"
    /\ Len(seq) <= VocabSize
    /\ phase' = "encoded"
    /\ encoded_len' = Len(seq)
    /\ UNCHANGED <<seq, decoded_len, special_count_init, special_count_now>>

Decode ==
    /\ phase = "encoded"
    /\ phase' = "decoded"
    /\ decoded_len' = encoded_len
    /\ UNCHANGED <<seq, encoded_len, special_count_init, special_count_now>>

Reset ==
    /\ phase = "decoded"
    /\ phase' = "idle"
    /\ \E s \in [1..MaxSymbols -> Symbols] :
        /\ seq' = s
        /\ special_count_init' = CountSpecial(s)
        /\ special_count_now' = CountSpecial(s)
    /\ encoded_len' = 0
    /\ decoded_len' = 0

Next ==
    \/ StartEncode
    \/ DirectVocabHit
    \/ MergeStep
    \/ FinishEncode
    \/ Decode
    \/ Reset

Spec ==
    Init /\ [][Next]_vars
    /\ WF_vars(StartEncode)
    /\ WF_vars(MergeStep)
    /\ WF_vars(FinishEncode)
    /\ WF_vars(Decode)

MergeTerminationProp ==
    [](phase = "merging" => <>(phase = "encoded"))

=============================================================================
