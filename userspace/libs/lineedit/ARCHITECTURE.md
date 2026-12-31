# Lineedit Library Architecture

The `lineedit` library provides a hosted C++23 interactive line editor, completion engine, and sandboxed plugin host.
It links only against `json`, `wsbc`, POSIX terminal interfaces, and the C++23 standard library.

## Component Flow

```mermaid
flowchart TD
    subgraph EditorLoop["Interactive Editing"]
        direction LR
        TtyIn["PosixTerminalIo (Input)"] --> Dec["Vt100Decoder"]
        Dec --> Ed["LineEditor"]
        Hist["HistoryStore"] --> Ed
        Comp["CompletionRegistry"] --> Ed
        Ed --> Ren["Vt100Renderer"]
        Ren --> TtyOut["PosixTerminalIo (Output)"]
    end

    subgraph Security["Allowlist and Plugins"]
        direction LR
        Guard["EnvGuard"] --> Sha["Sha256"]
        Host["PluginHost"] --> Sha
    end
```

## Modules

| Header | Source | Responsibility |
| :--- | :--- | :--- |
| `include/lineedit/SafeIo.hpp` | `src/SafeIo.cpp` | Bounded regular-file reads, mode `0600` atomic writes, constant-time equality, and terminal sanitisation. |
| `include/lineedit/Sha256.hpp` | `src/Sha256.cpp` | Bounded `SHA-256` hashing for files and byte buffers. |
| `include/lineedit/Vt100.hpp` | `src/Vt100.cpp` | Key decoding, 16-colour `VT100` rendering, and raw terminal input/output. |
| `include/lineedit/History.hpp` | `src/History.cpp` | Persistent `JSON` history, prefix autosuggestions, and fuzzy search. |
| `include/lineedit/Completion.hpp` | `src/Completion.cpp` | Declarative `JSON` completion schemas and bounded menu state. |
| `include/lineedit/Frecency.hpp` | `src/Frecency.cpp` | Directory jump ranking with frequency and recency decay. |
| `include/lineedit/EnvGuard.hpp` | `src/EnvGuard.cpp` | Hash-allowlisted `.vsh-env.json` loader and rollback guard. |
| `include/lineedit/PluginHost.hpp` | `src/PluginHost.cpp` | Capability-sandboxed Warspite bytecode (`WSBC`) plugin host. |
| `include/lineedit/Editor.hpp` | `src/Editor.cpp` | Bounded line buffer, highlight hook, and interactive read loop. |

## Isolation Boundary

- Allowed dependencies: `json`, `wsbc`, POSIX `termios` interfaces, and C++23 standard library.
- Forbidden imports: `victorios/`, `herald/`, `kernel/`, and `boot/` headers.
- Enforced automatically by `module_dag_check`.

## Related Documents

- Overview: [README.md](README.md)
- Maintenance: [AGENTS.md](AGENTS.md)
- Root Architecture: [../../../ARCHITECTURE.md](../../../ARCHITECTURE.md)
