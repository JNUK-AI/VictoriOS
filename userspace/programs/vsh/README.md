# Vsh Modern Shell

`vsh` is a command-first, brace-delimited hosted C++23 shell for VictoriOS.
It provides typed values, no implicit word-splitting, fail-closed errors, and unified byte-plus-structured pipelines.
Interactive editing, fuzzy history search, declarative `JSON` completions, directory guards, and capability-sandboxed Warspite bytecode (`WSBC`) plugins come from `lineedit`.

## Build and Test

```sh
cmake --build build --target vsh vsh_tests
ctest --test-dir build --no-tests=error --output-on-failure -R '^vsh_tests$'
```

## Example Usage

```text
ls /etc | where size > 100 | sort size | take 5
let flags = ["-n"]
try { grep ...$flags root /etc/passwd } catch err { echo $err.message }
```
