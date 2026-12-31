# Lineedit Library

`lineedit` is a reusable hosted C++23 interactive terminal library for VictoriOS.
It provides raw-mode `VT100` editing, live parser-backed syntax highlighting, prefix autosuggestions, and fuzzy history search.
It also includes declarative `JSON` completions, directory frecency ranking, allowlisted `.vsh-env.json` guards, and sandboxed Warspite bytecode (`WSBC`) plugins.

## Build and Test

Configure from the repository root with `BUILD_TESTING` and `VICTORIOS_LIBS_BUILD_TESTS` enabled.

```sh
cmake --build build --target lineedit lineedit_tests
ctest --test-dir build --no-tests=error --output-on-failure -R '^lineedit_tests$'
```

## Security Model

- Per-directory `.vsh-env.json` manifests execute zero code and require explicit path plus `SHA-256` approval.
- `WSBC` plugins verify pinned `SHA-256` digests before module admission and run with explicit capability grants only.
- Existing 16-colour `VT100` `CSI` and `SGR` sequences keep compatibility with the VictoriOS framebuffer console.
