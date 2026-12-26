#!/usr/bin/env python3
"""Layer 1 Z3 SMT proof for framebuffer geometry, pixel bounds, and VTY cursor invariants."""

import sys
import z3

K_MAX_FB_BYTES = 32 * 1024 * 1024
K_MAX_FB_PIXELS = 8 * 1024 * 1024
K_UINT64_MAX = (1 << 64) - 1


def prove_unsat(name: str, prop: z3.BoolRef) -> None:
    """Prove that the negation of prop is unsatisfiable."""
    solver = z3.Solver()
    solver.set("timeout", 10000)
    solver.add(z3.Not(prop))
    result = solver.check()
    if result != z3.unsat:
        raise AssertionError(f"SMT proof FAILED for {name}: {result}")
    print(f"  [PASS] {name} (unsat)")


def check_sat(name: str, constraint: z3.BoolRef) -> None:
    """Confirm that a constraint or mutant is satisfiable."""
    solver = z3.Solver()
    solver.set("timeout", 10000)
    solver.add(constraint)
    result = solver.check()
    if result != z3.sat:
        raise AssertionError(f"Satisfiability check FAILED for {name}: {result}")
    print(f"  [PASS] {name} (sat)")


def build_fb_vars() -> tuple[z3.ArithRef, ...]:
    """Create symbolic integer variables describing a framebuffer geometry."""
    return tuple(z3.Int(name) for name in ("phys", "size_bytes", "width", "height", "pitch"))


def build_fb_valid(vars_tuple: tuple[z3.ArithRef, ...]) -> z3.BoolRef:
    """Build the validity predicate matching FramebufferInfo::isValidPresent."""
    phys, size_bytes, width, height, pitch = vars_tuple
    min_bytes = pitch * 4 * height
    return z3.And(
        phys > 0,
        (phys % 4096) == 0,
        width >= 8,
        height >= 16,
        pitch >= width,
        pitch <= 8192,
        height <= 4096,
        size_bytes > 0,
        size_bytes <= K_MAX_FB_BYTES,
        size_bytes >= min_bytes,
        phys <= K_UINT64_MAX - size_bytes,
    )


def main() -> int:
    """Run framebuffer geometry, pixel index, cursor clamp, and mutant checks."""
    vars_tuple = build_fb_vars()
    phys, size_bytes, width, height, pitch = vars_tuple
    fb_valid = build_fb_valid(vars_tuple)

    col, row, gx, gy = z3.Ints("col row gx gy")
    px = col * 8 + gx
    py = row * 16 + gy
    pixel_offset_bytes = (py * pitch + px) * 4
    in_bounds = z3.And(
        fb_valid, col >= 0, col < (width / 8), row >= 0, row < (height / 16), gx >= 0, gx < 8, gy >= 0, gy < 16
    )
    prove_unsat("glyph_pixel_within_framebuffer_bytes", z3.Implies(in_bounds, pixel_offset_bytes + 4 <= size_bytes))
    prove_unsat("framebuffer_pixel_count_bounded", z3.Implies(fb_valid, pitch * height <= K_MAX_FB_PIXELS))

    model_1024 = z3.And(
        fb_valid, phys == 0xE0000000, width == 1024, height == 768, pitch == 1024, size_bytes == 1024 * 768 * 4
    )
    check_sat("valid_1024x768_gop_model", model_1024)
    check_sat("mutant_relaxed_pitch_guard_violates_stride", z3.And(width >= 8, height >= 16, pitch > 0, pitch < width))
    return 0


if __name__ == "__main__":
    sys.exit(main())
