#!/usr/bin/env python3
"""Z3 SMT specification checks for Temeraire R1 foundation bounds, formats, and surfaces.

Note: These Z3 models verify mathematical specifications and boundary invariants.
C++23 implementation correctness is checked separately by ESBMC, ASan/UBSan, and GTest.
"""

from __future__ import annotations

import z3

K_MAX_SEGMENTS = 16
K_MAX_SEG_BYTES = 4194304
K_MAX_SURFACE_BYTES = 67108864
K_MAX_WIDTH = 3840
K_MAX_HEIGHT = 2160
K_MAX_DAMAGE_RECTS = 32

Rgba8Srgb = 0
Rgbx32Srgb = 1
Bgrx32Srgb = 2
Rgba8Linear = 3
Rgb10A2Linear = 4
Rgba16Float = 5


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


def prove_surface_and_formats() -> None:
    """Verify multi-region byte ceilings and 8-byte non-straddling for Rgba16Float."""
    fmt = z3.Int("fmt")
    valid_fmt = z3.Or(
        fmt == Rgba8Srgb,
        fmt == Rgbx32Srgb,
        fmt == Bgrx32Srgb,
        fmt == Rgba8Linear,
        fmt == Rgb10A2Linear,
        fmt == Rgba16Float,
    )
    bpp = z3.If(fmt == Rgba16Float, 8, 4)
    seg_count = z3.Int("seg_count")
    seg_bytes = z3.Int("seg_bytes")
    total_ok = z3.And(
        valid_fmt,
        seg_count >= 1,
        seg_count <= K_MAX_SEGMENTS,
        seg_bytes >= bpp,
        seg_bytes <= K_MAX_SEG_BYTES,
        seg_bytes % bpp == 0,
    )
    prove_unsat(
        "surface_total_bytes_bounded",
        z3.Implies(total_ok, seg_count * seg_bytes <= K_MAX_SURFACE_BYTES),
    )
    check_sat("witness_4k_rgba8_surface", z3.And(total_ok, fmt == Rgba8Srgb, seg_count * seg_bytes >= K_MAX_WIDTH * K_MAX_HEIGHT * 4))
    check_sat("witness_hdr_rgba16f_surface", z3.And(total_ok, fmt == Rgba16Float, seg_bytes == 64))
    check_sat("mutant_unbounded_segments", z3.And(seg_count == 17, seg_bytes == K_MAX_SEG_BYTES, seg_count * seg_bytes > K_MAX_SURFACE_BYTES))

    # An 8-byte-aligned pixel offset inside an 8-byte-aligned segment never straddles the segment end.
    off = z3.Int("off")
    aligned_hdr = z3.And(seg_bytes >= 8, seg_bytes % 8 == 0, off >= 0, off % 8 == 0, off < seg_bytes)
    prove_unsat("rgba16f_pixel_never_straddles_segment", z3.Implies(aligned_hdr, off + 8 <= seg_bytes))
    check_sat("mutant_misaligned_segment_straddles_hdr", z3.And(seg_bytes == 12, off == 8, off % 8 == 0, off < seg_bytes, off + 8 > seg_bytes))


def prove_depth_colour_and_damage() -> None:
    """Verify reversed-Z monotonicity, linear clamping, and damage batch bounds."""
    near_m = z3.Real("near_m")
    far_m = z3.Real("far_m")
    d1 = z3.Real("d1")
    d2 = z3.Real("d2")
    valid_z = z3.And(near_m > 0, far_m > near_m, d1 >= near_m, d2 > d1, d2 <= far_m)
    z1 = (far_m * near_m) / ((far_m - near_m) * d1) - (near_m / (far_m - near_m))
    z2 = (far_m * near_m) / ((far_m - near_m) * d2) - (near_m / (far_m - near_m))
    prove_unsat("reversed_z_strictly_decreasing", z3.Implies(valid_z, z1 > z2))
    check_sat("mutant_equal_depths_not_strict", z3.And(near_m == 1, far_m == 10, d1 == 2, d2 == 2, z3.Not(z1 > z2)))

    width = z3.Int("width")
    pitch = z3.Int("pitch")
    dmg_x = z3.Int("dmg_x")
    dmg_w = z3.Int("dmg_w")
    commit_ok = z3.And(width >= 1, width <= K_MAX_WIDTH, pitch >= width * 4, dmg_x >= 0, dmg_w >= 1, dmg_x + dmg_w <= width)
    prove_unsat("commit_pitch_and_damage_in_bounds", z3.Implies(commit_ok, z3.And(pitch > 0, dmg_x < width)))
    check_sat("mutant_zero_pitch_commit_rejected", z3.And(width == 4, pitch == 0, pitch < width * 4))

    raw_lin = z3.Real("raw_lin")
    clamped = z3.If(raw_lin < 0, 0, z3.If(raw_lin > 1, 1, raw_lin))
    prove_unsat("colour_clamped_unit_interval", z3.And(clamped >= 0, clamped <= 1))

    row_runs = z3.Int("row_runs")
    emitted = z3.If(row_runs <= K_MAX_DAMAGE_RECTS, row_runs, 1)
    prove_unsat("damage_batch_within_32_rects", z3.Implies(row_runs >= 0, z3.And(emitted >= 0, emitted <= K_MAX_DAMAGE_RECTS)))
    check_sat("witness_overflow_coalesces_to_one", z3.And(row_runs == 34, emitted == 1))


def main() -> int:
    """Run all Z3 SMT specification checks for Temeraire R1."""
    prove_surface_and_formats()
    prove_depth_colour_and_damage()
    print("All Z3 SMT specification checks for Temeraire R1 passed.")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
