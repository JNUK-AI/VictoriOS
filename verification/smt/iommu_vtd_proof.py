#!/usr/bin/env python3
"""Layer 1 Z3 SMT formal proof for include/victorios/hal/IommuVtd.hpp."""

import sys
import z3

K_PAGE_SIZE = z3.BitVecVal(4096, 64)
K_PAGE_MASK = z3.BitVecVal(0x000FFFFFFFFFF000, 64)
K_LIMIT_39 = z3.BitVecVal(1 << 39, 64)
K_LIMIT_48 = z3.BitVecVal(1 << 48, 64)
ZERO64 = z3.BitVecVal(0, 64)


def prove(name: str, prop: z3.BoolRef) -> None:
    solver = z3.Solver()
    solver.add(z3.Not(prop))
    result = solver.check()
    if result != z3.unsat:
        model = solver.model() if result == z3.sat else None
        raise AssertionError(f"SMT proof FAILED for {name}: {result}, counterexample={model}")
    print(f"  [PASS] {name} (unsat)")


def check_sat(name: str, constraint: z3.BoolRef) -> None:
    solver = z3.Solver()
    solver.add(constraint)
    result = solver.check()
    if result != z3.sat:
        raise AssertionError(f"Non-vacuity check FAILED for {name}: {result}")
    print(f"  [PASS] {name} (sat, non-vacuous)")


def disjoint(b1: z3.BitVecRef, n1: z3.BitVecRef, b2: z3.BitVecRef, n2: z3.BitVecRef) -> z3.BoolRef:
    return z3.Or(z3.ULE(b1 + n1, b2), z3.ULE(b2 + n2, b1))


def _prove_dma_disjointness() -> z3.BoolRef:
    # 1. Disjoint device DMA windows cannot alias each other or kernel memory.
    b1, n1 = z3.BitVecs("b1 n1", 64)
    b2, n2 = z3.BitVecs("b2 n2", 64)
    k, nk = z3.BitVecs("k nk", 64)
    a1, a2, ak = z3.BitVecs("a1 a2 ak", 64)
    valid_ranges = z3.And(
        z3.UGT(n1, ZERO64),
        z3.UGT(n2, ZERO64),
        z3.UGT(nk, ZERO64),
        z3.ULE(b1, b1 + n1),
        z3.ULE(b2, b2 + n2),
        z3.ULE(k, k + nk),
        disjoint(b1, n1, b2, n2),
        disjoint(b1, n1, k, nk),
        disjoint(b2, n2, k, nk),
    )
    in_r1 = z3.And(z3.ULE(b1, a1), z3.ULT(a1, b1 + n1))
    in_r2 = z3.And(z3.ULE(b2, a2), z3.ULT(a2, b2 + n2))
    in_rk = z3.And(z3.ULE(k, ak), z3.ULT(ak, k + nk))
    prove(
        "disjoint_dma_domains_no_aliasing",
        z3.Implies(z3.And(valid_ranges, in_r1, in_r2, in_rk), z3.And(a1 != a2, a1 != ak, a2 != ak)),
    )
    return z3.And(
        valid_ranges,
        b1 == z3.BitVecVal(0x200000, 64),
        n1 == K_PAGE_SIZE * z3.BitVecVal(4, 64),
        b2 == z3.BitVecVal(0x210000, 64),
        n2 == K_PAGE_SIZE * z3.BitVecVal(4, 64),
        k == z3.BitVecVal(0x100000, 64),
        nk == K_PAGE_SIZE * z3.BitVecVal(16, 64),
    )


def _prove_slpt_and_mask() -> None:
    # 2. 39-bit 3-level SLPT page-index extraction is injective and preserves page alignment.
    v1, v2 = z3.BitVecs("v1 v2", 64)
    aligned_39 = lambda v: z3.And(z3.ULT(v, K_LIMIT_39), (v & z3.BitVecVal(0xFFF, 64)) == ZERO64)
    prove(
        "slpt_39bit_index_injective",
        z3.Implies(
            z3.And(
                aligned_39(v1),
                aligned_39(v2),
                z3.Extract(38, 30, v1) == z3.Extract(38, 30, v2),
                z3.Extract(29, 21, v1) == z3.Extract(29, 21, v2),
                z3.Extract(20, 12, v1) == z3.Extract(20, 12, v2),
            ),
            v1 == v2,
        ),
    )
    # 3. 48-bit 4-level SLPT page-index extraction is injective and preserves page alignment.
    aligned_48 = lambda v: z3.And(z3.ULT(v, K_LIMIT_48), (v & z3.BitVecVal(0xFFF, 64)) == ZERO64)
    prove(
        "slpt_48bit_index_injective",
        z3.Implies(
            z3.And(
                aligned_48(v1),
                aligned_48(v2),
                z3.Extract(47, 39, v1) == z3.Extract(47, 39, v2),
                z3.Extract(38, 30, v1) == z3.Extract(38, 30, v2),
                z3.Extract(29, 21, v1) == z3.Extract(29, 21, v2),
                z3.Extract(20, 12, v1) == z3.Extract(20, 12, v2),
            ),
            v1 == v2,
        ),
    )
    # 4. Page-aligned physical address is preserved by kVtdAddrMask.
    phys = z3.BitVec("phys", 64)
    prove(
        "vtd_addr_mask_preserves_aligned_phys",
        z3.Implies(
            (phys & ~K_PAGE_MASK) == ZERO64,
            ((phys & K_PAGE_MASK) | z3.BitVecVal(3, 64)) & K_PAGE_MASK == phys,
        ),
    )


def _prove_sagaw_and_domain_bounds() -> None:
    """Prove multi-DRHD SAGAW intersection and CAP.ND domain limits."""
    s1, s2 = z3.BitVecs("sagaw1 sagaw2", 8)
    inter = s1 & s2
    prove(
        "sagaw_intersection_subset",
        z3.Implies(inter != z3.BitVecVal(0, 8), z3.And((inter & ~s1) == z3.BitVecVal(0, 8), (inter & ~s2) == z3.BitVecVal(0, 8))),
    )
    nd = z3.BitVec("nd", 64)
    dom_id = z3.BitVec("dom_id", 64)
    max_dom = z3.BitVecVal(1, 64) << (z3.BitVecVal(4, 64) + z3.BitVecVal(2, 64) * nd)
    prove(
        "cap_nd_domain_id_strictly_bounded",
        z3.Implies(
            z3.And(z3.ULT(nd, z3.BitVecVal(7, 64)), z3.UGT(dom_id, ZERO64), z3.ULT(dom_id, max_dom)),
            z3.ULE(dom_id, z3.BitVecVal(65535, 64)),
        ),
    )


def main() -> int:
    """Run all Z3 SMT proofs for IommuVtd.hpp."""
    print("Running Z3 SMT proofs for include/victorios/hal/IommuVtd.hpp...")
    witness = _prove_dma_disjointness()
    _prove_slpt_and_mask()
    _prove_sagaw_and_domain_bounds()
    check_sat("non_vacuous_disjoint_e1000_ahci_kernel", witness)
    print("All Z3 SMT proofs for IommuVtd.hpp passed.")
    return 0


if __name__ == "__main__":
    try:
        raise SystemExit(main())
    except AssertionError as exc:
        print(str(exc), file=sys.stderr)
        raise SystemExit(1)
