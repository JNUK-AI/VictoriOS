# HTTP/1.1 Subset Library (`http`) Architecture

This library parses HTTP/1.1 requests, decodes bounded chunked bodies, blocks smuggling, and enforces irreversible header commits.
It resides under `userspace/libs/http/` as an isolated hosted C++23 library with zero core OS back-dependencies.

## Component Flow

```mermaid
flowchart LR
    Wire["TCP Bytes"] --> Frame["inspectRequestFraming"]
    Frame --> Parse["parseRequest"]
    Parse --> Auth["extractBearerToken"]
    Resp["ResponseWriter"] --> Open["Open"]
    Open --> Commit["HeadersCommitted"]
    Commit --> Closed["Closed"]
```

## Modules and Layout

| Path | Responsibility |
| :--- | :--- |
| `include/http/Types.hpp`, `src/Types.cpp` | HTTP method, status code, header, and error types. |
| `include/http/Parser.hpp`, `src/Parser.cpp` | Framing inspector, request parser, chunk decoder, and Bearer helper. |
| `include/http/ResponseWriter.hpp`, `src/ResponseWriter.cpp` | State-checked response writer preventing post-commit overrides. |
| `tests/HttpTest.cpp` | Host `GTest` suite for parsing, framing, auth, chunking, and CORS. |
| `models/sysml/HttpModel.sysml` | `SysML` v2 model and verification traces. |
| `verification/tla/HttpResponseCommit.tla` | `TLA+` header-commit safety model with `HttpResponseCommit.cfg`. |
| `verification/fuzz/fuzz_http.cpp` | Bounded `libFuzzer` target checking parser and framer parity. |

## Requirements and Standards

| Requirement | Summary | Normative Source |
| :--- | :--- | :--- |
| `HTTP-001` | Parse valid HTTP/1.1 requests and reject malformed or oversized input. | RFC 9112 Section 3, 6.3 |
| `HTTP-002` | Extract case-insensitive `Authorization: Bearer` tokens. | RFC 6750 Section 2.1 |
| `HTTP-003` | Forbid status overrides after committing streaming headers. | RFC 9112 Section 6 |
| `HTTP-004` | Use hosted C++23 and the standard library with zero back-dependencies. | ISO/IEC 14882:2024 |
| `HTTP-005` | Decode chunked bodies, block TE+CL smuggling, and support keep-alive. | RFC 9112 Section 7.1, 9.3 |

## Formal Verification Invariants

- `StreamAlways200Inv`: Streaming commits always send status `200`.
- `ClosedImpliesCommittedInv`: Closed writers always commit headers first.
- `OpenHasNoHeadersInv`: Open writers emit zero header bytes.

## Isolation Boundary

- Allowed dependencies: None (C++23 standard library only).
- Forbidden imports: `victorios/`, `herald/`, `kernel/`, and `boot/` headers.
- Enforced automatically by `vanguard.py dag` and `sysml_verify`.

## Related Documents

- Overview: [README.md](README.md)
- Engineering Rules: [AGENTS.md](AGENTS.md)
- Root Architecture: [../../../ARCHITECTURE.md](../../../ARCHITECTURE.md)
