# Graph and geometry contracts

The consumer assigns stable positive integer identifiers. Zero denotes a miss.
A rectangle includes its top and left edges. Reverse paint order resolves overlapping rectangles.
The library never reads a window or a framebuffer.

Insert vertices before edges. Inspect each `Link` result. A failed insertion changes neither adjacency list.
The graph accepts 4096 vertices and 16384 directed edges. Allocate the graph outside small thread stacks.

Each traversal marks vertices on entry to its queue. The start belongs to its own closure.
The [finite model](verification/tla/Traversal.tla) checks a cycle and an isolated vertex.

Call `layout` after topology changes. The algorithm selects the smallest ready vertex.
It uses the first pending identifier when a cycle prevents progress.
Each acyclic layer follows its longest parent path. Identifiers determine row order.
The consumer supplies pixel spacing and the camera transform.
