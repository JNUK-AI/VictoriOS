# Agent Guide — `userspace/libs/temeraire/`

- Update `models/sysml/temeraire_*.sysml` before modifying headers, sources, or kernels.
- Keep `userspace/libs/temeraire/` free of third-party dependencies and free of `victorios/` includes.
- Keep public headers free of C++ standard library containers so `ESBMC` runs stay fast and bounded.
- Run `temeraire_tests`, `Z3` `SMT`, `TLA+`, `ESBMC`, `libFuzzer`, and shared Vanguard gates after edits.
