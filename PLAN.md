# VictoriOS workbench packages

Use the library worktree based on 935db0a43f2a9fecf995baba2cb69cf0434f1292.
The report pilot uses Vanguard base 1cd4af6278d2a858c381fcbcb10ac9fa7e84941f.
Warspite supplies the frozen v1 corpus on base 7de0b949540564188ad6406ad62866a3cda06def.

| Package | Decision and evidence |
| --- | --- |
| VO-01 | [JSON evaluation](userspace/libs/json/verification/VO-01.md) at 44c129f. Keep authorisation outside the existing parser. |
| VO-02 | [Runtime API](userspace/libs/wsbc/include/wsbc/Runtime.hpp). The native host accepted the valid modules and rejected nine invalid variants. The paired replay passed 32 checks. |
| VO-03 | [Geometry](userspace/libs/diagram/include/diagram/Geometry.hpp). Match the Orion half-open boundary rule. Pick the last painted overlap. |
| VO-04 | [Graph](userspace/libs/diagram/include/diagram/Graph.hpp). Flag missing endpoints. Visit cycles once and retain isolated vertices. |
| VO-05 | [Replay](userspace/libs/diagram/tests/DiagramTest.cpp). Both insertion orders agreed for 1245 vertices and 3680 links. Compare each position and both reachability sets. |
| VO-06 | [Core cycle ratios](tools/benchmark-ratios.ws). The host supplies cycles per operation. Seven dimensionless ratios matched. Missing or zero samples omit the key. |
| VO-07 | Deferred. Neither compiler target has approval. |

The hosted libraries have independent CMake builds. Both model checks and the Admission and Traversal specifications passed.
The native replay runs without a compiler. Node drives the comparison only.
Use an existing configured build and run these commands from the repository root.

```sh
cmake --build build --target diagram_tests wsbc_tests wsbc-run
ctest --test-dir build --no-tests=error --output-on-failure -R '^(diagram_tests|wsbc_tests|webkit_format_check|doxygen_coverage_check|ste100_style_check|module_dag_check|code_standards_check)$'
node ../Warspite/verification/wsbc/replay.mjs - build/userspace/libs/wsbc/wsbc-run
(cd ../Vanguard && sh scripts/migration/clean.sh)
```

Use Vanguard scripts/migration/run.mjs ratios with one flat sample object on standard input.
The three reference cases cover complete, partial and empty inputs. QEMU collection remains separate.
