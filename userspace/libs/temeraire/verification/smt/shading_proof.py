#!/usr/bin/env python3
"""Z3 SMT specification checks for Temeraire R4 shadows, probes, baking, and rain shading.

Note: These Z3 models verify mathematical specifications and boundary invariants.
C++23 implementation correctness is checked separately by ESBMC, ASan/UBSan, and GTest.
"""

from __future__ import annotations

import z3

K_MAX_PROBES = 8
K_MAX_BAKE_RES = 4096


def prove_unsat(name: str, prop: z3.BoolRef) -> None:
    """Prove a property by showing its negation is unsatisfiable."""
    solver = z3.Solver()
    solver.add(z3.Not(prop))
    if solver.check() != z3.unsat:
        raise AssertionError(f"SMT proof FAILED for {name}")
    print(f"  [PASS] {name} (unsat)")


def check_sat(name: str, expr: z3.BoolRef) -> None:
    """Confirm satisfiability for valid witnesses and relaxed-guard mutants."""
    solver = z3.Solver()
    solver.add(expr)
    if solver.check() != z3.sat:
        raise AssertionError(f"Satisfiability check FAILED for {name}")
    print(f"  [PASS] {name} (sat)")


def main() -> int:
    """Verify texel snapping, specular clamp, probe partition-of-unity, and puddle darkening."""
    pos = z3.Real("pos")
    texel = z3.Real("texel")
    snapped_idx = z3.ToInt(pos / texel)
    snapped = z3.ToReal(snapped_idx) * texel
    valid_texel = z3.And(texel > 0, pos >= 0)
    prove_unsat("shadow_snap_bounds_error", z3.Implies(valid_texel, z3.And(snapped <= pos, pos - snapped < texel)))
    check_sat("mutant_unsnapped_exceeds_texel", z3.And(valid_texel, pos >= texel))

    spec = z3.Real("spec")
    clamped_spec = z3.If(spec < 0, 0, z3.If(spec > 8, 8, spec))
    prove_unsat("specular_energy_bounded", z3.And(clamped_spec >= 0, clamped_spec <= 8))

    w0, w1 = z3.Reals("w0 w1")
    wsum = w0 + w1
    n0 = w0 / wsum
    n1 = w1 / wsum
    prove_unsat(
        "probe_weights_partition_of_unity",
        z3.Implies(z3.And(w0 >= 0, w1 >= 0, wsum > 0), z3.And(n0 + n1 == 1, n0 >= 0, n1 >= 0)),
    )
    probe_req = z3.Int("probe_req")
    active_probes = z3.If(probe_req < 0, 0, z3.If(probe_req > K_MAX_PROBES, K_MAX_PROBES, probe_req))
    prove_unsat("interior_probe_count_clamped", z3.And(active_probes >= 0, active_probes <= K_MAX_PROBES))

    res = z3.Int("res")
    prove_unsat("light_bake_face_texels_positive", z3.Implies(z3.And(res >= 1, res <= K_MAX_BAKE_RES), res * res * 6 >= 6))

    water = z3.Real("water")
    wetness = z3.If(water < 0, 0, z3.If(water > 1, 1, water))
    darken = 1 - 0.65 * wetness
    prove_unsat("wet_darkening_bounded", z3.And(darken >= z3.Q(35, 100), darken <= 1))
    check_sat("witness_wet_puddle_darkens", z3.And(water == 2, darken < 1))
    print("All Z3 SMT specification checks for Temeraire R4 passed.")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
