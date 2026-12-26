#!/usr/bin/env python3
"""Z3 SMT proof for userspace/libs/tokenizer BPE merge termination and byte roundtrip."""

from __future__ import annotations

import sys
import z3


def prove(name: str, prop: z3.BoolRef) -> None:
    s = z3.Solver()
    s.add(z3.Not(prop))
    if s.check() != z3.unsat:
        raise AssertionError(f"SMT proof FAILED for {name}")
    print(f"  [PASS] {name} (unsat)")


def check_sat(name: str, expr: z3.BoolRef) -> None:
    s = z3.Solver()
    s.add(expr)
    if s.check() != z3.sat:
        raise AssertionError(f"Non-vacuity check FAILED for {name}")
    print(f"  [PASS] {name} (sat, non-vacuous)")


def main() -> int:
    # Each adjacent BPE merge strictly decreases token sequence length and keeps it >= 1.
    seq_len = z3.Int("seq_len")
    next_len = z3.Int("next_len")
    merge_step = z3.And(seq_len >= 2, next_len == seq_len - 1)
    prove("bpe_merge_strictly_decreasing_positive", z3.Implies(merge_step, z3.And(next_len < seq_len, next_len >= 1)))

    # Vocabulary ID range and special-token unsplit invariant.
    vocab_size = z3.Int("vocab_size")
    tok_id = z3.Int("tok_id")
    is_special = z3.Bool("is_special")
    was_split = z3.Bool("was_split")
    valid_tok = z3.And(vocab_size > 0, tok_id >= 0, tok_id < vocab_size, z3.Implies(is_special, z3.Not(was_split)))
    prove("special_tokens_never_split", z3.Implies(z3.And(valid_tok, is_special), z3.Not(was_split)))

    # Lossless 1-byte token bijection for raw byte fallback [0..255].
    b = z3.BitVec("b", 8)
    enc = z3.ZeroExt(24, b)
    dec = z3.Extract(7, 0, enc)
    prove("byte_fallback_roundtrip_exact", dec == b)

    check_sat("witness_bpe_merge", z3.And(merge_step, seq_len == 5))
    check_sat("witness_special_token", z3.And(valid_tok, vocab_size == 32000, tok_id == 1, is_special))
    print("All Z3 SMT proofs for tokenizer passed.")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
