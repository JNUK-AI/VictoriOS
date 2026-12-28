# Portable runtime and diagram libraries

## Executive Summary

The browser and native hosts need consistent selection, layout and execution behaviour.
The new libraries isolate graph calculations and bytecode execution from their consumers.
Both temporal checks passed. The replay matched all 1245 vertices.

## Architecture and Behaviour

```mermaid
flowchart LR
    Host --> Runtime
    Runtime --> Verification
    Runtime --> Execution
    Diagram --> Geometry
    Diagram --> Graph
```

## Formal Model and Analysis

The reference graph partitions identifiers into requirements and files. Reversing insertion order preserves the position of each identifier.

$$
N = 772 + 473 = 1245
$$

## Quantitative Results

```mermaid
xychart-beta
    title "Reference counts"
    x-axis ["Requirements", "Files"]
    y-axis "Count" 0 --> 772
    bar [772, 473]
```

## Verification Evidence

Eight checks passed for the libraries and shared standards. The admission and traversal models passed.
The native replay and the trusted compiler agreed across 32 checks.
The cycle report matched complete, partial and empty input.

## Risks and Limits

The library checks cover hosted execution. The system verification remains a separate push gate.
