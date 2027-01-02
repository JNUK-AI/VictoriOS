# Architecture — `userspace/libs/diagram/`

The portable diagram library provides half-open rectangle picking, directed graph reachability, and layered grid layout.
It stores all state inside caller-owned fixed-capacity arrays with zero heap allocation and zero standard-library headers.

## Storage and Picking Model

`Box` defines a half-open rectangle `[left, right) x [top, bottom)` in canvas coordinates.
`pick(boxes, count, x, y)` scans in reverse paint order and returns the last matching identifier or zero.
`Graph` stores up to `4096` vertices and `16384` directed edges in dual forward and reverse adjacency lists (`heads[2]` and `arcs[2]`).

![Diagram library half-open picking and caller-owned graph storage](docs/figures/graph-and-picking-model.svg)

## Dataflow

```mermaid
flowchart LR
    Boxes["Box[count]"] --> Pick["pick() -> id or 0"]
    Insert["insert(id)"] --> Connect["connect(from, to) -> Link"]
    Connect --> Closure["closure(start, reverse) -> Reach"]
    Connect --> Layout["layout() -> Position[4097]"]
    Layout --> Find["find(id) -> const Position*"]
```

## Header-to-Requirement Map

| Header | Symbols and Limits | Requirements |
| :--- | :--- | :--- |
| `include/diagram/Geometry.hpp` | `Box`, `pick(boxes, count, x, y)` | `VICTORIOS-DIAGRAM-001`, `VICTORIOS-DIAGRAM-002` |
| `include/diagram/Graph.hpp` | `capacity = 4096`, `edgeLimit = 16384`, `Link`, `Position`, `Reach`, `Graph` | `VICTORIOS-DIAGRAM-003`..`009` |
