--------------------------- MODULE OpenCLBackend ----------------------------
(*
 * Standalone formal specification for the reusable lib/opencl dlopen runtime
 * and device resource lifecycle.
 * Scoped strictly to Herald requirements: REQ-008, REQ-009, REQ-010, REQ-011.
 * Covers library requirements: OCL-001, OCL-002, OCL-003, OCL-003-06, OCL-003-23, OCL-003-24, OCL-003-25, OCL-002-18, OCL-002-19, OCL-005-01, OCL-005-02, OCL-005-03, OCL-005-04, OCL-005-06, OCL-005-07, OCL-005-10, OCL-005-11, OCL-005-12, OCL-005-13, OCL-005-14, OCL-005-15, OCL-005-16, OCL-005-17, OCL-005-18, OCL-005-19, OCL-005-20, OCL-005-21, OCL-005-22, OCL-005-23, OCL-005-24, OCL-005-25, OCL-005-26, OCL-003-27.
 *
 * Normative references:
 *   - POSIX.1-2024 (dlopen / dlsym / dlclose)
 *   - Khronos OpenCL 1.2 / 3.0 specification
 *)
EXTENDS Naturals, TLC, Sequences

CONSTANT MaxBuffers, MaxOps

(* OCL-005-25. Each of four passes writes 16 rows of eight fragments.
   Invert the rotation and bound the last input and packed weight bytes.
   The same slot supplies the two row halves of each matrix operand. *)
Q80FragmentInv ==
    /\ \A lid \in 0..127, pass \in 0..3 :
        LET row == (lid \div 8) + 16 * pass
            part == lid % 8
            slot == (row + part) % 8
            offset == 34 * (part \div 4) + 2 + 8 * (part % 4)
        IN /\ row * 8 + slot < 512
           /\ (slot + 8 - (row % 8)) % 8 = part
           /\ (row % 16) * 8 + part = lid
           /\ row \div 16 = pass
           /\ offset % 2 = 0
           /\ offset + 8 <= 68
           /\ part * 8 + 8 <= 64
    /\ \A lane \in 0..31, step \in 0..3, band \in 0..3 :
        LET row == (lane % 16) + band * 16
            part == 2 * step + (lane \div 16)
        IN /\ (row + part) % 8 = ((lane % 16) + part) % 8
           /\ 8 * part = 16 * step + 8 * (lane \div 16)

(* OCL-005-21. A pair in one wave owns a whole column.
   The inverse mapping proves unique ownership of both ordered halves. *)
DeltaColumnInv ==
    \A lid \in 0..255 :
        LET wave == lid \div 32
            side == (lid \div 16) % 2
            col == wave * 16 + (lid % 16)
            peer == wave * 32 + (1 - side) * 16 + (lid % 16)
            owner == wave * 32 + (lid % 16)
            slot == 2 * (col % 64) + (col \div 64)
        IN /\ peer \div 32 = wave
           /\ peer % 16 = lid % 16
           /\ (peer \div 16) % 2 = 1 - side
           /\ col < 128
           /\ (col \div 16) * 32 + side * 16 + (col % 16) = lid
           /\ (side * 64 + 63) * 128 + col < 16384
           /\ owner = IF side = 0 THEN lid ELSE peer
           /\ slot < 128
           /\ 64 * (slot % 2) + (slot \div 2) = col

(* OCL-005-22. Preserve each pair of squares and the order of both
   children at every node of the original shared reduction. *)
RECURSIVE SharedLeaves(_, _), WaveLeaves(_, _)
SharedLeaves(lane, stride) ==
    IF stride = 64 THEN <<lane, lane + 64>>
    ELSE SharedLeaves(lane, 2 * stride) \o SharedLeaves(lane + stride, 2 * stride)
WaveLeaves(lane, stride) ==
    IF stride = 32 THEN <<lane, lane + 64, lane + 32, lane + 96>>
    ELSE WaveLeaves(lane, 2 * stride) \o WaveLeaves(lane + stride, 2 * stride)

DeltaPrepareInv ==
    /\ SharedLeaves(0, 1) = WaveLeaves(0, 1)
    /\ \A lane \in 0..31, part \in 0..3 :
        LET index == lane + 32 * part
        IN /\ index < 128
           /\ index % 32 = lane
           /\ index \div 32 = part
    /\ \A keys \in {1, 2, 8, 16, 32}, head \in 0..31 :
        /\ (keys + (head % keys)) * 128 + 127 < 2 * keys * 128
        /\ (2 * keys + head) * 128 + 127 < (2 * keys + 32) * 128

(* OCL-003-27. Leave the generic launch intact for all other shapes. *)
DeltaLaunchInv ==
    \A width \in {64, 127, 128, 129, 256}, available \in BOOLEAN :
        LET localSize == IF available /\ width = 128 THEN 32 ELSE 64
        IN /\ (localSize = 32 => available /\ width = 128)
           /\ (localSize = 64 => ~available \/ width # 128)
           /\ (32 * localSize) \div localSize = 32

(* OCL-002-19. One packed triple and four coefficients belong to each channel.
   Compare the retained samples with the sequential shift for all binary windows. *)
FourTapInv ==
    /\ \A n \in {1, 31, 32, 33, 8192} : \A c \in {0, n-1} :
        LET stateBase == 3 * c
            weightBase == 4 * c
        IN /\ stateBase + 2 < 3 * n
           /\ weightBase + 3 < 4 * n
           /\ \A k \in 0..2 : (stateBase + k) \div 3 = c
           /\ \A k \in 0..3 : (weightBase + k) \div 4 = c
    /\ \A h \in [1..3 -> 0..1], x \in 0..1 :
        LET taps == <<h[1], h[2], h[3], x>>
            first == [h EXCEPT ![1] = h[2]]
            second == [first EXCEPT ![2] = first[3]]
        IN /\ taps = Append(h, x)
           /\ <<h[2], h[3], x>> = [second EXCEPT ![3] = x]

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

(* OCL-005-17. Label every output bit by its source in the 12-byte GGUF header.
   The packed word orders the two scales before the two minima. *)
ExpertScaleInv ==
    \A chunk \in 0..3, field \in 0..3, bit \in 0..5 :
        LET kind == field \div 2
            group == 2*chunk + (field % 2)
            pair == 2*(chunk % 2) + (field % 2)
            direct == 8*(4*kind + pair) + bit
            packed == IF chunk < 2 THEN direct
                      ELSE IF bit < 4 THEN 64 + 8*pair + 4*kind + bit
                      ELSE direct + 2
            reference == IF group < 4 THEN 32*kind + 8*group + bit
                         ELSE IF bit >= 4 THEN 32*kind + 8*(group-4) + bit + 2
                         ELSE 8*(group+4) + 4*kind + bit
        IN /\ packed = reference
           /\ packed \in 0..95
           /\ 8*field + bit < 32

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

(* OCL-005-11. Mixing and fused expert projections only consume lane zero. Each pair represents an ordered binary addition.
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

(* OCL-005-26. SparseWaveInv supplies the ordered reduction partners.
   Each lane reads four nibbles in each half of a 256-element head.
   Each 18-byte block holds a two-byte scale and sixteen packed bytes. *)
SparseBatchInv ==
    /\ \A lane \in 0..31, half \in 0..1, elem \in 0..3 :
        LET col == 128 * half + 4 * lane + elem
            block == 4 * half + (lane \div 8)
            payload == 4 * (lane % 4) + elem
            shift == 4 * ((lane \div 4) % 2)
        IN /\ block = col \div 32
           /\ payload = col % 16
           /\ shift = IF col % 32 < 16 THEN 0 ELSE 4
           /\ 18 * block + 2 + payload < 144
    /\ \A heads \in {1,2,4,8,16}, q \in 0..15, pos \in {0,1,131071,131073} :
        LET kv == q \div (16 \div heads)
            offset == (pos * heads + kv) * 144
        IN /\ kv < heads
           /\ offset + 144 <= (pos + 1) * heads * 144
           /\ offset = pos * (heads * 144) + kv * 144

    (* A group of 256 lanes fills two positions per pass. Each valid
       position has exactly one writer for each key and value fragment. *)
    /\ \A width \in {2,4,8} : \A i \in 0..(width-1), item \in 0..127 :
        LET lid == (i % 2) * 128 + item
            pass == i \div 2
        IN /\ lid < 256
           /\ 2 * pass + (lid \div 128) = i
           /\ lid % 64 = item % 64
           /\ i * 128 + (lid % 128) = 256 * pass + lid
           /\ 256 * pass + lid < width * 128
    /\ \A width \in {2,4,8}, count \in 0..17, i \in 0..16 :
        LET base == (i \div width) * width
        IN (i < count) <=> (base < count /\ (i % width) < (count - base))

(* OCL-005-23. SparseWaveInv proves the partners at strides below 16.
   Each lane retains exactly the four elements it can overwrite after the sum. *)
RecurrentGateInv ==
    /\ \A width \in {127,128,129,256}, stride \in {0,12288} :
         LET direct == width = 128 /\ stride = 0
         IN direct => width = 4 * 32 /\ stride = 0
    /\ \A lane \in 0..31, part \in 0..3 :
         LET d == lane * 4 + part
         IN /\ d < 128
            /\ d \div 4 = lane
            /\ d % 4 = part
            /\ (IF lane < 16 THEN lane + 16 ELSE lane - 16) \in 0..31
    /\ \A head \in 0..31, offset \in {0,1,8192} :
         LET last == head * 128 + 127
         IN /\ last < 4096
            /\ offset + last < offset + 4096
            /\ (offset = 8192 => offset + last < 12288)

(* OCL-005-24. Each half-wave owns two adjacent rows. The second
   accumulator is active only when its entire half-wave owns a second row. *)
ExpertRowInv ==
    LET leaves == [lane \in 0..31 |-> lane]
        a(v) == MixPair(leaves, 8, v)
        b(v) == MixPair(a(v), 4, v)
        c(v) == MixPair(b(v), 2, v)
        d(v) == MixPair(c(v), 1, v)
    IN /\ \A first \in {0, 16} : d(TRUE)[first] = d(FALSE)[first]
       /\ \A rows \in {1, 2, 3, 4, 33, 34, 35, 2048} :
           LET lastGroup == (rows - 1) \div 4
               base == 4 * lastGroup
           IN {base + 2 * (lane \div 16) + index :
                  lane \in {0,16}, index \in 0..1} \cap (0..(rows-1)) = base..(rows-1)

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
    \A extra \in BOOLEAN, rows \in {260, 2047, 2048, 2049, 8191, 8192, 8193, 12287, 12288, 12289,
                                    99327, 99328, 99329, 124159, 124160, 124161, 148991, 148992, 148993, 248320},
       cols \in {512, 2016, 2048, 2080, 4064, 4096, 4128} :
        LET selected == IF rows <= 320 /\ cols >= 2048 /\ extra THEN "split"
                        ELSE IF extra /\ ((rows = 2048 /\ cols = 4096)
                                          \/ (rows \in {99328, 124160, 148992} /\ cols = 2048)) THEN "pair"
                        ELSE IF rows \in {8192, 12288} /\ cols = 2048 /\ extra THEN "tall"
                        ELSE "general"
        IN /\ (selected = "tall") <=> (extra /\ <<rows, cols>> \in {<<8192, 2048>>, <<12288, 2048>>})
           /\ (selected = "pair") <=> (extra /\ <<rows, cols>> \in
                    {<<2048, 4096>>, <<99328, 2048>>, <<124160, 2048>>, <<148992, 2048>>})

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

(* OCL-005-13. OutputScaleInv proves the same quartet mapping for iterations 0..15.
   The final pair bounds earlier pairs because the packed stride is positive. *)
VocabularyPairInv ==
    \A rows \in {99328, 124160, 148992} :
        LET groups == rows \div 2
            weightBytes == IF rows = 99328 THEN 216137728 ELSE IF rows = 124160 THEN 270172160 ELSE 324206592
            outputBytes == IF rows = 99328 THEN 397312 ELSE IF rows = 124160 THEN 496640 ELSE 595968
        IN /\ groups * 2 = rows
           /\ groups * 32 = rows * 16
           /\ rows * 2176 = weightBytes
           /\ rows * 4 = outputBytes
           /\ \A lane \in 0..31, i \in 0..15 :
              LET block == lane \div 8 + 4*i
                  sub == 4*(lane % 8)
                  address == (groups-1)*4352 + 2176 + 34*block
              IN /\ block < 64
                 /\ address % 2 = 0
                 /\ address + 2 + sub + 4 <= weightBytes
                 /\ lane*4 + 128*i = block*32 + sub
                 /\ (lane*4 + 128*i + 4)*4 <= 8192

(* OCL-005-16. Two adjacent quartets share a loop pass.
   Flatten each pass in source order at both block strides. *)
PairedScaleInv ==
    \A stride \in {4, 16} : \A lane \in 0..(8 * stride - 1) :
        LET blocks(pass, half) ==
                [j \in 1..4 |-> lane \div 8 + stride * (8 * pass + 4 * half + j - 1)]
            pair(pass) == blocks(pass, 0) \o blocks(pass, 1)
        IN pair(0) \o pair(1) = [i \in 1..16 |-> lane \div 8 + stride * (i - 1)]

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

(* OCL-005-18. Each quartet broadcasts two half scales per stream.
   The last output coordinate bounds all earlier rows. *)
MixUpScaleInv ==
    \A lane \in 0..31, stream \in 0..3, part \in 0..1 :
        LET owner == 4 * (lane \div 4) + stream
            block == owner \div 8 + 4 * part
            offset == 4 * (lane % 8)
            row == (owner % 4) * 2048 + 2047
            address == 272 * row + 34 * block
        IN /\ owner \in 0..31
           /\ owner \div 4 = lane \div 4
           /\ row = stream * 2048 + 2047
           /\ block = lane \div 8 + 4 * part
           /\ address % 2 = 0
           /\ address + 2 + offset + 4 <= 2228224
           /\ 32 * block + offset + 4 <= 256

(* OCL-005-19. The first two permutations select one byte in each
   eight-entry bank. The last selects the same position in the chosen bank.
   MixLaneZeroInv covers the unchanged lane-zero addition tree. *)
ExpertNibbleInv ==
    \A byte \in 0..255, pos \in 0..3, half \in 0..1 :
        LET idx == IF half = 0 THEN byte % 16 ELSE byte \div 16
            pick == idx % 8
            selector == pos + 4 * (idx \div 8)
        IN /\ pick \in 0..7
           /\ selector \in 0..7
           /\ selector % 4 = pos
           /\ 8 * (selector \div 4) + pick = idx

(* OCL-005-20. Check the ordered vector offsets and bounds for every lane.
   MixLaneZeroInv checks the addition tree that produces the score. *)
RouterScoreInv ==
    \A lane \in 0..31, i \in 0..15 :
        LET column == 4 * lane + i * 128
            last == 255 * 2048 + column + 3
        IN /\ column = 4 * (lane + 32 * i)
           /\ column % 4 = 0
           /\ column + 3 < 2048
           /\ last < 524288
           /\ (column \div 4) % 32 = lane
           /\ column \div 128 = i

(* OCL-003-24: two argument slots. A failed prefix, a different kernel
   or a released buffer forces every slot through the setter again. *)
DecodeBindingInv ==
    \A prior, requested \in [1..2 -> 0..1], completed \in 0..2,
       sameKernel, live \in BOOLEAN :
        LET valid == completed = 2 /\ sameKernel /\ live
            writes == {i \in 1..2 : ~valid \/ prior[i] # requested[i]}
            result == [i \in 1..2 |-> IF i \in writes THEN requested[i] ELSE prior[i]]
        IN result = requested /\ (~valid => writes = 1..2)

(* OCL-003-25 and OCL-002-18. Check two full ring turns, including
   all supported compression ratios. The closing key comes from input. *)
SingleKeyInv ==
    \A pos \in 0..31, ratio \in {1,2,4,8} :
        LET complete == (pos + 1) % ratio = 0
            start == (pos \div ratio) * ratio
            reads == {p % 16 : p \in {q \in start..pos : q < pos}}
            dest == pos % 16
            groups == ((pos + 1) \div ratio) - (pos \div ratio)
            copies == IF complete THEN 0 ELSE 1
        IN /\ groups + copies = 1
           /\ dest \in 0..15
           /\ complete => (dest \notin reads /\ start + ratio = pos + 1)

(* OCL-003-26. A successful in-order blocking read retires prior writes.
   Wrap otherwise requires a wait. An enqueue failure retains the cursor. *)
UploadInv ==
    \A used \in 0..4, size \in 1..4, readDone, waited, success \in BOOLEAN :
        LET pending == IF readDone THEN 0 ELSE used
            wrap == pending + size > 4
            base == IF wrap THEN 0 ELSE pending
            allowed == ~wrap \/ waited
            cursor == IF allowed /\ success THEN base + size ELSE pending
        IN /\ cursor <= 4
           /\ (allowed => (readDone \/ waited \/ base >= used))
           /\ ((~allowed \/ ~success) => cursor = pending)

(* OCL-003-28. Model byte counts in MiB for the long prefill run. *)
ScoreScratchInv ==
    \A need \in {3,4,5,7,9,17,33,65,97,128}, old \in {0,3,4,8,16,32,64,96} :
        LET powers == {1,2,4,8,16,32,64,128}
            ceiling == CHOOSE x \in powers : x >= need /\ x < 2 * need
            target == IF old * 2 < need THEN need ELSE
                      IF old * 2 < ceiling THEN old * 2 ELSE ceiling
        IN (need > old) =>
            /\ need <= target
            /\ target <= ceiling
            /\ target <= 128
            /\ (old = 96 => target = 128)

(* OCL-003-29. Count application references. Commands already in the queue
   keep their own references until completion. *)
ScoreLifetimeInv ==
    \A old \in {0,64,128}, need \in {1,128}, released, allocated \in BOOLEAN :
        LET grow == need > old
            canCreate == grow /\ (old = 0 \/ released)
            retained == IF canCreate THEN 0 ELSE old
            fresh == IF canCreate /\ allocated THEN need ELSE 0
            finalCap == retained + fresh
        IN /\ (fresh > 0 => retained = 0)
           /\ (canCreate /\ ~allocated => finalCap = 0)
           /\ (~canCreate => finalCap = old)
           /\ (canCreate /\ allocated => finalCap >= need)

(* -------------------- Temporal Properties -------------------- *)

EventuallyClosedCleanly ==
    <>(phase = "Closed" /\ ~lib_loaded /\ live_buffers = 0 /\ live_events = 0)

=============================================================================
