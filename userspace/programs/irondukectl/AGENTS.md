# `irondukectl` Agent Engineering Guide

Follow the repository engineering rules when editing `userspace/programs/irondukectl/`.

- Update `models/sysml/irondukectl_reqs.sysml` before adding or changing functionality.
- Keep local `@VerificationTrace` entries in bijection with requirement definitions.
- Keep `verification/smt/irondukectl_proof.py` passing (`unsat`, `sat`, and mutant `sat`).
- Avoid host C++ STL headers so sources compile for host and position-independent executable (PIE) targets.
- Keep every file within `<= 800` lines and every function within `<= 50` body lines.
- Apply `pledge` and `unveil` confinement before opening `/dev/ironduke` or any offline image path.
- Honour `NO_COLOR`, `--no-colour`, and `--json` without emitting American National Standards Institute (ANSI) escape bytes.
- Never modify upstream `external/fs/ironduke/src/irondukectl/main.cpp`.
