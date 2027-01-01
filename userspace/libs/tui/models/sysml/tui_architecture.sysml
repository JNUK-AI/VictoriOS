package TuiBlocks {
    doc /* Reusable zero-dependency C++23 VT100 terminal user interface library under userspace/libs/tui/. */

    port def FrameStreamPort {
        doc /* Buffered VT100 escape sequence output stream port. */
    }

    port def KeyInputPort {
        doc /* Non-blocking byte stream input port for keyboard events. */
    }

    part def CellCanvasPart {
        doc /* Bounded double-buffered 2D terminal cell grid up to 320 by 120 cells. */
    }

    part def StyleEncoderPart {
        doc /* ANSI 16-colour SGR encoder with NO_COLOR suppression and pure ASCII glyph fallback. */
    }

    part def Vt100EmitterPart {
        doc /* Differential VT100 frame serialiser meeting a 10 ms frame budget. */
        port outStream : FrameStreamPort;
    }

    part def LayoutEnginePart {
        doc /* Deterministic horizontal and vertical viewport rectangle partitioner. */
    }

    part def WidgetToolkitPart {
        doc /* Reusable panel box, utilisation bar, sparkline, and scrollable table widgets. */
    }

    part def TerminalSessionPart {
        doc /* RAII POSIX termios session guard and resize signal tracker. */
        port outStream : FrameStreamPort;
    }

    part def KeyDecoderPart {
        doc /* Bounded finite-state VT100 escape and key input decoder. */
        port inStream : KeyInputPort;
    }

    action def RenderFrameAction {
        doc /* Diff consecutive cell grids and flush minimal VT100 sequences to the terminal stream. */
    }

    part def TuiLibrary {
        doc /* Top-level reusable terminal UI library component with zero external runtime dependencies. */
        part canvas : CellCanvasPart;
        part style : StyleEncoderPart;
        part emitter : Vt100EmitterPart;
        part layout : LayoutEnginePart;
        part widgets : WidgetToolkitPart;
        part session : TerminalSessionPart;
        part decoder : KeyDecoderPart;
        action renderFrame : RenderFrameAction;
    }
}
