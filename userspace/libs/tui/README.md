# Reusable Terminal User Interface Library (`tui`)

`userspace/libs/tui/` provides a zero-dependency C++23 `VT100` terminal user interface (`TUI`) library for VictoriOS userspace programs.
It implements bounded cell rendering (`<= 320` by `120` cells) and `10 ms` differential `VT100` frame serialisation.
The library also provides area-conserving viewport splitting, reusable widgets, `NO_COLOR`/`ASCII` fallbacks, a `RAII` `termios` session guard, and a `50 ms` key decoder.

## Build and Test

```bash
cmake -S userspace/libs/tui -B build-tui -DCMAKE_CXX_COMPILER=/usr/bin/clang++
cmake --build build-tui
ctest --test-dir build-tui --output-on-failure
```

## Formal Assurance

- `models/sysml/tui_requirements.sysml`: Normative requirements `TUI-001` through `TUI-004`.
- `models/sysml/tui_architecture.sysml`: Component parts, ports, and actions.
- `models/sysml/tui_verification.sysml`: Verification trace bindings.
- `verification/smt/canvas_layout_proof.py`: `Z3` `SMT` proof of canvas bounds and layout area conservation.
- `verification/smt/key_decoder_proof.py`: `Z3` `SMT` proof of escape buffer bounds, `50 ms` flush, and table truncation.
- `verification/tla/TerminalSession.tla`: `TLA+` lifecycle model proving terminal restoration.
