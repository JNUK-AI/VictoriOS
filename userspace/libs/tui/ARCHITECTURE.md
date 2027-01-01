# Architecture — `userspace/libs/tui/`

The `tui` library separates pure rendering logic from `POSIX` terminal control across four layers:

1. **Cell Buffer and Style Encoding (`Canvas`, `StyleEncoder`):** Enforce `320` by `120` bounds and clip writes safely. Suppress colour escapes under `NO_COLOR` and support pure `ASCII`.
2. **Differential Emission (`Vt100Emitter`):** Compare consecutive `Canvas` frames. Emit minimal `VT100` cursor moves and `SGR` transitions into one buffer.
3. **Geometry and Widgets (`Layout`, `GraphWidgets`, `TableWidget`):** Partition rectangles with exact span conservation. Paint titled boxes, utilisation bars, sparklines, and scrollable tables.
4. **Session and Input (`TerminalSession`, `KeyDecoder`):** Guard raw `termios` mode, handle `SIGWINCH`/`SIGINT`/`SIGTERM`, and decode `VT100` key sequences within `50 ms`.

The library imports zero third-party headers and zero VictoriOS kernel headers.
