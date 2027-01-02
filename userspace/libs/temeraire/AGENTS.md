# Agent Guide — `userspace/libs/temeraire/`

- Update `models/sysml/temeraire_*.sysml` before modifying headers, sources, or kernels.
- Keep `userspace/libs/temeraire/` free of third-party dependencies and free of `victorios/` includes.
- Keep public headers free of C++ standard library containers so `ESBMC` runs stay fast and bounded.
- Run `temeraire_tests`, `Z3` `SMT`, `TLA+`, `ESBMC`, `libFuzzer`, and shared Vanguard gates after edits.

## Guardrails from Escape Records (`ESC-2027-001`..`011`)

- **Format-aware pixel stride (`ESC-2027-004`):** Never hardcode `4` bytes per pixel; call `bytesPerPixel(format)` or `bytesPerPixelForColourSpace(space)` so `Rgba16Float` uses `8` bytes per pixel.
- **No simulated hardware bypasses (`ESC-2027-001`, `MISRA-M23-048`):** Retain real `OpenCL` 1.2 handles with rollback on failure, or report CPU fallback honestly.
- **Rule-of-Five on internal pools (`ESC-2027-005`, `MISRA-M23-046`):** Rebind interior pointers on copy and move (as in `CommandList2D`), or delete copy and move operations.
- **Reject null non-empty spans (`ESC-2027-009`, `MISRA-M23-047`):** Separate `count == 0` (`Ok`) from `ptr == nullptr` (`InvalidArgument`) before reading buffers.
- **Bound public array loops (`ESC-2027-010`, `MISRA-M23-049`):** Validate caller-supplied counts against fixed member-array ceilings before indexing.
- **Keep validated accessors `const` (`ESC-2027-011`, `MISRA-M23-050`):** Never return mutable references to validated private state such as `RenderTarget::arena()`.
- **Correct 3D geometry and blending (`ESC-2027-002`, `ESC-2027-003`):** Compute the inverse-transpose normal matrix, check every vertex attribute for finiteness, and blend translucent triangles without depth writes.
- **Hole-aware glyph geometry (`ESC-2027-007`):** Flatten quadratic curve endpoints and bridge inner hole contours during ear clipping.
- **Non-tautological formal proofs (`ESC-2027-008`, `SMT_INLINE_TAUTOLOGY`):** Link `Z3` obligations to non-trivial invariants and cover implicit enum ordinals (`ENUM_COVERAGE_IN_FORMAL_MODEL`).

## Guardrails from Deep Audit Escape Records (`ESC-2027-012`..`026`)

- **Separate translucent pick depth (`ESC-2027-012`):** Track nearest visible pick depth independently from opaque `msaaDepth`.
- **Non-overlapping stroke bands (`ESC-2027-013`):** Apply caps only at open endpoints and join closing edges without overlapping quads.
- **Multi-island glyph triangulation (`ESC-2027-014`):** Classify nested holes by Jordan depth, reject ray misses, and reject text runs over `128` characters.
- **Dirty-tile clear and trapezoidal anti-aliasing (`ESC-2027-015`):** Clear dirty tiles before 2D replay, mirror full-frame `MSAA` colour, and integrate trapezoidal spans.
- **Perspective splits and fail-closed render (`ESC-2027-016`, `ESC-2027-017`):** Weight split midpoints by clip `W`, pre-validate frames before clearing, and premultiply fallback tint alpha.
- **Tile-binned culling and centroid shading (`ESC-2027-019`, `ESC-2027-020`):** Cull back faces, bin through `TileBinner3D`, hoist edge setup, and shade once per covered pixel.
- **Batched `OpenCL` and compact memory (`ESC-2027-021`..`026`):** Batch device tile dispatches, allocate staging lazily, keep `TilePartition` within `17 kB`, and support `bindTileScratch`.
