# Agent Guide — `userspace/programs/vtop/`

- Update `models/sysml/vtop_*.sysml` before adding or changing modules.
- Link only `userspace/libs/tui/`; never import third-party libraries or VictoriOS kernel headers.
- Keep `vtop` strictly read-only by default and preserve two-step interactive signal confirmation invariants.
- Run `tui_tests`, `vtop_tests`, formal proofs, and Vanguard quality gates after every change.
