# Vsh Modern Shell Architecture

`vsh` is VictoriOS's forward-looking, command-first, brace-delimited interactive shell.
It links strictly against `lineedit`, `json`, `wsbc`, POSIX process interfaces, and the C++23 standard library.

## Pipeline Architecture

```mermaid
flowchart LR
    Line["lineedit::LineEditor"] --> Lex["Lexer"]
    Lex --> Ast["Arena AstProgram"]
    Ast --> Eval["Iterative Evaluator"]
    Eval --> Built["Structured Builtins"]
    Eval --> Pipe["Unified '|' Pipeline"]
    Pipe --> Posix["POSIX External Tools"]
    Built --> Val["Typed Value / JSON / Table"]
    Host["wsbc PluginHost"] --> Line
```

## Modules

| Header | Source | Responsibility |
| :--- | :--- | :--- |
| `include/vsh/Value.hpp` | `src/Value.cpp` | Typed values with iterative `JSON`, line, and table codecs. |
| `include/vsh/Lexer.hpp` | `src/Lexer.cpp` | Bounded tokeniser and live syntax-highlight classifier. |
| `include/vsh/Ast.hpp` | — | Arena-indexed syntax tree node records. |
| `include/vsh/Parser.hpp` | `src/Parser.cpp` | Iterative brace-block parser with depth bounds. |
| `include/vsh/Evaluator.hpp` | `src/Evaluator.cpp` | Fail-closed lexical evaluator with `try`/`catch`. |
| `include/vsh/Builtins.hpp` | `src/Builtins.cpp` | Structured data, navigation, environment, and plugin commands. |
| `include/vsh/Pipeline.hpp` | `src/Pipeline.cpp` | RAII descriptor-safe unified `|` pipeline executor. |
| `include/vsh/Config.hpp` | `src/Config.cpp` | Draft-07 schema-validated `JSON` configuration loader. |
| `include/vsh/Shell.hpp` | `src/Shell.cpp` | Interactive session coordinator and prompt renderer. |
| — | `src/Main.cpp` | Command-line flag parsing and process entry point. |

## Related Documents

- Overview: [README.md](README.md)
- Maintenance: [AGENTS.md](AGENTS.md)
- Root Architecture: [../../../ARCHITECTURE.md](../../../ARCHITECTURE.md)
