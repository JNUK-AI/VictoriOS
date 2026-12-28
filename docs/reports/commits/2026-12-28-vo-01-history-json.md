# Assurance history input evaluation (VO-01)

## Executive Summary

Four new tests confirm that the hosted JSON library can decode the assurance history records.
The parser keeps its existing interface. The caller converts byte offsets to character positions after it validates the input.

## Architecture and behaviour

```mermaid
flowchart LR
    Input[Validated text] --> Parser[JSON parser]
    Parser -->|Value| Record[Caller checks identity]
    Parser -->|Syntax failure| Offset[Caller converts position]
```

The tests use the frozen file contents. No test needs another project or a model server.

## Mathematical analysis

For valid Unicode text, count leading bytes before the selected byte position.
Each scalar has one leading byte. The test selects the comma when the parser reports the following brace.

$$
p(b) = \sum_{i=0}^{b-1} [x_i < 128 \lor x_i \geq 192]
$$

## Quantitative findings

```mermaid
xychart-beta
    title "JSON tests by scope"
    x-axis ["Existing", "History"]
    y-axis "Tests" 0 --> 5
    bar [5, 4]
```

## Verification evidence

All nine JSON tests passed. The full suite passed 21 checks in 920.19 s.
The model checker explored 172 distinct states. The new invariant detected a variant that permitted malformed input to reach validation.

## Risks and limits

The [evaluation](../../../userspace/libs/json/verification/VO-01.md) describes limits on integer precision, identity and diagnostic translation.
The caller still needs a real file grant and output bindings.
