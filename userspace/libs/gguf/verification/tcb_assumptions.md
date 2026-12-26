# Trusted Computing Base (TCB) Assumptions — `gguf`

This document records the operating-system boundary files for `userspace/libs/gguf`.

## Audited Boundaries

| File | Scope |
| :--- | :--- |
| `userspace/libs/gguf/src/MappedFile.cpp` | `POSIX` `open`, `fstat`, `mmap`, and `munmap` wrappers for read-only model file mapping. |
