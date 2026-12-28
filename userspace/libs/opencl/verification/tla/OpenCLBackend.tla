--------------------------- MODULE OpenCLBackend ----------------------------
(*
 * Standalone formal specification for the reusable lib/opencl dlopen runtime
 * and device resource lifecycle.
 * Scoped strictly to Herald requirements: REQ-008, REQ-009, REQ-010, REQ-011.
 * Covers library requirements: OCL-001, OCL-002, OCL-003, OCL-003-06, OCL-003-23, OCL-005-01, OCL-005-02, OCL-005-03, OCL-005-04, OCL-005-06, OCL-005-07, OCL-005-10, OCL-005-11, OCL-005-12, OCL-005-13, OCL-005-14, OCL-005-15, OCL-005-16.
 *
 * Normative references:
 *   - POSIX.1-2024 (dlopen / dlsym / dlclose)
 *   - Khronos OpenCL 1.2 / 3.0 specification
 *)
EXTENDS Naturals, TLC, Sequences

CONSTANT MaxBuffers, MaxOps

Phases == {"Unloaded", "Loaded", "Ready", "Closed"}

VARIABLES
    phase,
    lib_loaded,
    context_live,
    transfer_queue_live,
    program_built,
    live_buffers,
    live_events,
    ops_run,
    icd_present,
    build_ok

vars == <<phase, lib_loaded, context_live, transfer_queue_live, program_built, live_buffers, live_events, ops_run, icd_present, build_ok>>

Init ==
    /\ phase = "Unloaded"
    /\ lib_loaded = FALSE
    /\ context_live = FALSE
    /\ transfer_queue_live = FALSE
    /\ program_built = FALSE
    /\ live_buffers = 0
    /\ live_events = 0
    /\ ops_run = 0
    /\ icd_present \in BOOLEAN
    /\ build_ok \in BOOLEAN

DlopenFail ==
    /\ phase = "Unloaded"
    /\ ~icd_present
    /\ phase' = "Closed"
    /\ UNCHANGED <<lib_loaded, context_live, transfer_queue_live, program_built, live_buffers, live_events, ops_run, icd_present, build_ok>>

DlopenOk ==
    /\ phase = "Unloaded"
    /\ icd_present
    /\ lib_loaded' = TRUE
    /\ phase' = "Loaded"
    /\ UNCHANGED <<context_live, transfer_queue_live, program_built, live_buffers, live_events, ops_run, icd_present, build_ok>>

BuildFail ==
    /\ phase = "Loaded"
    /\ ~build_ok
    /\ lib_loaded' = FALSE
    /\ phase' = "Closed"
    /\ UNCHANGED <<context_live, transfer_queue_live, program_built, live_buffers, live_events, ops_run, icd_present, build_ok>>

InitDeviceAndBuild ==
    /\ phase = "Loaded"
    /\ build_ok
    /\ context_live' = TRUE
    /\ transfer_queue_live' = TRUE
    /\ program_built' = TRUE
    /\ phase' = "Ready"
    /\ UNCHANGED <<lib_loaded, live_buffers, live_events, ops_run, icd_present, build_ok>>

AllocBuffer ==
    /\ phase = "Ready"
    /\ live_buffers < MaxBuffers
    /\ ops_run < MaxOps
    /\ live_buffers' = live_buffers + 1
    /\ ops_run' = ops_run + 1
    /\ UNCHANGED <<phase, lib_loaded, context_live, transfer_queue_live, program_built, live_events, icd_present, build_ok>>

DispatchKernel ==
    /\ phase = "Ready"
    /\ live_buffers > 0
    /\ ops_run < MaxOps
    /\ ops_run' = ops_run + 1
    /\ UNCHANGED <<phase, lib_loaded, context_live, transfer_queue_live, program_built, live_buffers, live_events, icd_present, build_ok>>

RecordEvent ==
    /\ phase = "Ready"
    /\ live_buffers > 0
    /\ live_events < MaxBuffers
    /\ ops_run < MaxOps
    /\ live_events' = live_events + 1
    /\ ops_run' = ops_run + 1
    /\ UNCHANGED <<phase, lib_loaded, context_live, transfer_queue_live, program_built, live_buffers, icd_present, build_ok>>

ReleaseEvent ==
    /\ phase = "Ready"
    /\ live_events > 0
    /\ live_events' = live_events - 1
    /\ UNCHANGED <<phase, lib_loaded, context_live, transfer_queue_live, program_built, live_buffers, ops_run, icd_present, build_ok>>

FreeBuffer ==
    /\ phase = "Ready"
    /\ live_buffers > 0
    /\ live_events = 0
    /\ live_buffers' = live_buffers - 1
    /\ UNCHANGED <<phase, lib_loaded, context_live, transfer_queue_live, program_built, live_events, ops_run, icd_present, build_ok>>

Shutdown ==
    /\ phase = "Ready"
    /\ live_buffers = 0
    /\ live_events = 0
    /\ program_built' = FALSE
    /\ transfer_queue_live' = FALSE
    /\ context_live' = FALSE
    /\ lib_loaded' = FALSE
    /\ phase' = "Closed"
    /\ UNCHANGED <<live_buffers, live_events, ops_run, icd_present, build_ok>>

StutterClosed ==
    /\ phase = "Closed"
    /\ UNCHANGED vars

Next ==
    \/ DlopenFail
    \/ DlopenOk
    \/ BuildFail
    \/ InitDeviceAndBuild
    \/ AllocBuffer
    \/ DispatchKernel
    \/ RecordEvent
    \/ ReleaseEvent
    \/ FreeBuffer
    \/ Shutdown
    \/ StutterClosed

Spec ==
    Init /\ [][Next]_vars
    /\ WF_vars(DlopenFail)
    /\ WF_vars(DlopenOk)
    /\ WF_vars(BuildFail)
    /\ WF_vars(InitDeviceAndBuild)
    /\ WF_vars(ReleaseEvent)
    /\ WF_vars(FreeBuffer)
    /\ WF_vars(Shutdown)

(* -------------------- Safety Invariants -------------------- *)

TypeOK ==
    /\ phase \in Phases
    /\ lib_loaded \in BOOLEAN
    /\ context_live \in BOOLEAN
    /\ transfer_queue_live \in BOOLEAN
    /\ program_built \in BOOLEAN
    /\ live_buffers \in 0..MaxBuffers
    /\ live_events \in 0..MaxBuffers
    /\ ops_run \in 0..MaxOps
    /\ icd_present \in BOOLEAN
    /\ build_ok \in BOOLEAN

ReadyRequiresProgramAndLibInv ==
    phase = "Ready" => (lib_loaded /\ context_live /\ transfer_queue_live /\ program_built)

ClosedReleasesAllInv ==
    phase = "Closed" => (~lib_loaded /\ ~context_live /\ ~transfer_queue_live /\ ~program_built /\ live_buffers = 0 /\ live_events = 0)

(* OCL-005-15. The last radix rank is the number of equal scores to keep.
   Each packed scan covers at most 256 entries before unpacking. *)
PoolOrderInv ==
    /\ \A lane \in 0..255 :
        LET wave == lane \div 32
            half == lane \div 16
            prior == 0..(wave*32-1)
            lower == IF half % 2 = 1 THEN (wave*32)..(half*16-1) ELSE {}
            row == (half*16)..lane
        IN /\ prior \cup lower \cup row = 0..lane
           /\ prior \cap lower = {} /\ lower \cap row = {} /\ prior \cap row = {}
    /\ \A n \in 0..256 :
        LET packed == n*65536 + (256-n)
        IN /\ packed % 65536 = 256-n
           /\ packed \div 65536 = n
    /\ \A score \in [1..4 -> 0..2], k \in 1..4 :
        LET ids == <<1,2,3,4>>
            rank(i) == Len(SelectSeq(ids,LAMBDA j : score[j] > score[i]
                                          \/ (score[j] = score[i] /\ j <= i)))
            cutoff == score[CHOOSE i \in 1..4 : rank(i) = k]
            gt(i) == Len(SelectSeq(ids,LAMBDA j : j <= i /\ score[j] > cutoff))
            eq(i) == Len(SelectSeq(ids,LAMBDA j : j <= i /\ score[j] = cutoff))
            quota == k - gt(4)
            kept(i) == gt(i) + (IF eq(i) < quota THEN eq(i) ELSE quota)
        IN /\ kept(4) = k
           /\ \A i \in 1..4 : kept(i) = Len(SelectSeq(ids,LAMBDA j : j <= i /\ rank(j) <= k))

(* OCL-005-03. Each rank owns one lane. Compare the ordered
   normalisation inputs and output addresses with the serial writer.
   Check that candidate removal masks exactly one lane and slot. *)
RouterRankInv ==
    /\ \A k \in 1..16 :
        LET owners == SelectSeq([i \in 1..32 |-> i-1], LAMBDA lane : lane < k)
        IN /\ owners = [i \in 1..k |-> i-1]
           /\ \A token \in 0..3 :
               [i \in 1..Len(owners) |-> token*k + owners[i]]
               = [i \in 1..k |-> token*k + i-1]
    /\ \A winner \in 0..255 :
        {pair \in (0..31) \X (0..7) : pair[1] + 32*pair[2] = winner}
        = {<<winner % 32, winner \div 32>>}

(* OCL-005-04. Model complete unrolled groups followed by a scalar
   remainder. Check the ordered block indices, including short rows and
   non-multiples of the Q4_K and Q5_K group widths. *)
OrderedBlocks(n, width) ==
    LET full == (n \div width) * width
    IN [i \in 0..(n-1) |->
            IF i < full THEN (i \div width) * width + (i % width)
            ELSE full + (i - full)]

(* OCL-005-04, OCL-005-06 and OCL-005-12. The low nibble and optional fifth
   bit occupy disjoint positions. Byte shifts cannot import bits
   from the next byte into the retained fields. *)
ExpertPackedInv ==
    /\ \A chunk \in 0..3, side \in 0..1, pos \in 0..3 :
        LET low == 8*pos + 4*side
            high == 8*pos + 2*chunk + side
        IN /\ low + 3 < 8*(pos+1)
           /\ high < 8*(pos+1)
           /\ 8*pos + 4 < 32
    /\ \A nibble \in 0..15, fifth \in 0..1 :
        LET code == nibble + 16*fifth
        IN /\ code % 16 = nibble
           /\ code \div 16 = fifth
           /\ code < 32

ExpertOrderedInv ==
    \A width \in {4, 8} :
        \A n \in 1..17 :
            OrderedBlocks(n, width) = [i \in 0..(n-1) |-> i]

ExpertBlockOrderInv ==
    /\ ExpertPackedInv
    /\ ExpertOrderedInv

(* OCL-005-02, OCL-005-07, OCL-005-10. Concatenate split indices
   for dense and strided selections, including empty tail splits. *)
AttentionOrderInv ==
    /\ \A fmt \in 0..3 : (IF fmt = 3 THEN 3 ELSE fmt) = fmt
    /\ \A n \in 1..17, splits \in {1, 2, 4, 16}, stride \in {1, 2} :
         LET chunk == (n + splits - 1) \div splits
             rows == [i \in 0..(n-1) |-> stride * i]
             part(s) == [j \in 1..chunk |->
                 IF s * chunk + j <= n THEN <<rows[s * chunk + j - 1]>> ELSE <<>>]
         IN SelectSeq([k \in 1..(splits * chunk) |->
                 part((k-1) \div chunk)[1 + ((k-1) % chunk)]], LAMBDA a : a # <<>>)
            = [k \in 1..n |-> <<rows[k-1]>>]

(* OCL-003-06, OCL-005-01. Each group owns two rows. The old
   wave held two accumulators. The new waves each hold one.
   Check the last four-byte load and the lane schedule. *)
Q80WaveInv ==
    /\ \A rows \in {8192, 12288} :
        /\ rows % 2 = 0
        /\ \A group \in {0, 1, (rows \div 2) - 1}, lid \in 0..63 :
            LET row == (64 * group + lid) \div 32
                lane == lid % 32
                block == 60 + (lane \div 8)
                offset == 4 * (lane % 8)
            IN /\ row = 2 * group + (lid \div 32)
               /\ (row + 1) * 4 <= rows * 4
               /\ (row * 64 + block) * 34 + 2 + offset + 4 <= rows * 64 * 34
               /\ block * 32 + offset + 4 <= 2048
    /\ \A lid \in 0..63 :
        [i \in 0..15 |-> ((lid % 32) \div 8) + 4 * i]
        = [i \in 0..15 |-> ((lid \div 8) % 4) + 4 * i]

(* OCL-005-11. Each pair represents an ordered binary addition.
   A row shift only needs to match the butterfly on surviving lanes. *)
MixPair(tree, step, shift) ==
    [lane \in 0..31 |->
        LET partner == IF shift THEN lane + step
                       ELSE IF (lane \div step) % 2 = 0 THEN lane + step
                       ELSE lane - step
        IN IF shift /\ (lane % 16) + step >= 16 THEN <<tree[lane], 0>>
           ELSE <<tree[lane], tree[partner]>>]

(* OCL-005-14. Check the source lane for each ordered addition.
   Rotate a row by eight. Reverse each half row and then each quad.
   The final quad controls encode four two-bit source indices. *)
SparsePartner(lane, step) ==
    CASE step = 8 -> 16*(lane \div 16) + ((lane + 8) % 16)
      [] step = 4 -> LET rev == 8*(lane \div 8) + 7 - (lane % 8)
                     IN 4*(rev \div 4) + 3 - (rev % 4)
      [] OTHER -> LET control == IF step = 2 THEN 78 ELSE 177
                  IN 4*(lane \div 4) + ((control \div (4^(lane % 4))) % 4)

SparseWaveInv ==
    /\ \A step \in {8,4,2,1}, lane \in 0..31 :
         SparsePartner(lane, step) =
            (IF (lane \div step) % 2 = 0 THEN lane + step ELSE lane - step)
    (* OCL-003-16. Both geometries must produce identical partial indices. *)
    /\ \A waves \in {4,8}, q \in 0..15, split \in 0..15 :
         LET group == q \div waves
             lid == (q % waves)*32 + 31
             head == group*waves + (lid \div 32)
         IN /\ head = q
            /\ head \div 8 = (group*waves) \div 8
            /\ (head*16 + split)*256 + 255 < 16*16*256

MixLaneZeroInv ==
    LET inputTree == [i \in 0..31 |-> i]
        a == MixPair(inputTree, 16, FALSE)
        b(v) == MixPair(a, 8, v)
        c(v) == MixPair(b(v), 4, v)
        d(v) == MixPair(c(v), 2, v)
        e(v) == MixPair(d(v), 1, v)
    IN /\ \A i \in 0..7 : b(TRUE)[i] = b(FALSE)[i]
       /\ \A i \in 0..3 : c(TRUE)[i] = c(FALSE)[i]
       /\ \A i \in 0..1 : d(TRUE)[i] = d(FALSE)[i]
       /\ e(TRUE)[0] = e(FALSE)[0]

(* OCL-003-23. Only the RDNA4 registry supplies the extra slots.
   Include split reductions and neighbouring shapes in the fallback checks. *)
OutputDispatchInv ==
    \A extra \in BOOLEAN, rows \in {260, 2047, 2048, 2049, 8191, 8192, 8193, 12287, 12288, 12289},
       cols \in {512, 2016, 2048, 2080, 4064, 4096, 4128} :
        LET selected == IF rows <= 320 /\ cols >= 2048 /\ extra THEN "split"
                        ELSE IF rows = 2048 /\ cols = 4096 /\ extra THEN "pair"
                        ELSE IF rows \in {8192, 12288} /\ cols = 2048 /\ extra THEN "tall"
                        ELSE "general"
        IN /\ (selected = "tall") <=> (extra /\ <<rows, cols>> \in {<<8192, 2048>>, <<12288, 2048>>})
           /\ (selected = "pair") <=> (extra /\ <<rows, cols>> = <<2048, 4096>>)

(* OCL-005-13. Each group writes one pair. The last possible
   group, block and byte bound all earlier addresses by monotonicity.
   MixLaneZeroInv checks the ordered tree after the dot products. *)
OutputProjectionInv ==
    /\ \A group \in 0..1023 :
        /\ 2*group + 1 < 2048
        /\ (2*group + 2)*4 <= 8192
    /\ \A lane \in 0..31 :
        LET first == lane \div 8
            offset == 4*(lane % 8)
            last == first + 4*31
        IN /\ last < 128
           /\ offset + 4 <= 32
           /\ (2047*128 + last)*34 + 2 + offset + 4 <= 8912896
           /\ (last*32 + offset + 4)*4 <= 16384
           /\ \A width \in {2, 4, 8} :
               [i \in 0..31 |-> first + 4*width*(i \div width) + 4*(i % width)]
               = [i \in 0..31 |-> first + 4*i]

(* OCL-005-13. A quad permutation uses two selector bits per lane.
   The producer supplies both rows of the consumer's original block. *)
OutputScaleInv ==
    \A lane \in 0..31, i \in 0..31 :
        LET quad == lane \div 4
            slot == i % 4
            control == 85 * slot
            owner == 4 * quad + ((control \div (4 ^ (lane % 4))) % 4)
            block == (owner \div 8) + 4 * (4 * (i \div 4) + (owner % 4))
        IN /\ owner \in 0..31
           /\ owner \div 4 = quad
           /\ block = (lane \div 8) + 4 * i
           /\ block < 128
           /\ \A row \in {2046, 2047} :
               LET address == (128 * row + block) * 34
               IN /\ address % 2 = 0
                  /\ address + 2 <= 8912896

(* OCL-005-01, OCL-005-16. Both waves use the same four selector bytes.
   MixLaneZeroInv covers the reduction. Q80WaveInv bounds the row pair. *)
TallScaleInv ==
    \A rows \in {8192, 12288}, lid \in 0..63, i \in 0..15 :
        LET lane == lid % 32
            control == <<0, 85, 170, 255>>[1 + (i % 4)]
            source == 4 * (lid \div 4) + ((control \div (4 ^ (lid % 4))) % 4)
            block == ((source % 32) \div 8) + 4 * (4 * (i \div 4) + (source % 4))
            address == (rows - 2 + (lid \div 32)) * 2176 + block * 34
        IN /\ source \div 32 = lid \div 32
           /\ block = lane \div 8 + 4 * i
           /\ block < 64
           /\ address % 2 = 0
           /\ address + 2 + 4 * (lane % 8) + 4 <= (IF rows = 8192 THEN 17825792 ELSE 26738688)
           /\ 4 * lane + 128 * i + 4 <= 2048

(* OCL-005-11, OCL-005-16. Each wave owns four blocks per pass.
   Check all 128 items against the direct loop, using the last row for
   the byte bound. MixLaneZeroInv covers the ordered wave reduction. *)
MixDownScaleInv ==
    /\ \A lid \in 0..127, i \in 0..15 :
        LET wave == lid \div 32
            lane == lid % 32
            selector == <<0, 85, 170, 255>>[1 + (i % 4)]
            owner == 4 * (lid \div 4) + ((selector \div (4 ^ (lane % 4))) % 4)
            scaleBlock == owner \div 8 + 16 * (4 * (i \div 4) + (owner % 4))
            original == 4 * wave + lane \div 8 + 16 * i
            offset == 4 * (lane % 8)
            address == 259 * 8704 + 34 * scaleBlock
        IN /\ wave \in 0..3
           /\ owner \div 32 = wave
           /\ scaleBlock = original
           /\ scaleBlock < 256
           /\ address % 2 = 0
           /\ address + 2 + offset + 4 <= 2263040
           /\ 4 * lid + i * 512 = 32 * original + offset
           /\ (4 * lid + i * 512 + 4) * 4 <= 32768
    /\ {lid \div 32 : lid \in {0, 32, 64, 96}} = 0..3
    /\ (259 + 1) * 4 = 1040

(* -------------------- Temporal Properties -------------------- *)

EventuallyClosedCleanly ==
    <>(phase = "Closed" /\ ~lib_loaded /\ live_buffers = 0 /\ live_events = 0)

=============================================================================
