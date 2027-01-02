package VictoriosVtyRequirements {
    doc /* Framebuffer virtual terminal, keyboard driver, and windowed launch requirements. */
    private import VictoriosNormativeRef::*;

    requirement def <'VICTORIOS-VTY-001'> FramebufferBootHandoff {
        @NormativeRef {
            'standard' = "UEFI 2.10";
            volume = "Protocols";
            clause = "Sec. 12.9";
            normType = "shall";
        }
        doc /* The boot handoff shall discover a linear framebuffer and validate its geometry before kernel entry. */
    }

    requirement def <'VICTORIOS-VTY-001-01'> FramebufferBootHandoffLeaf01 {
        @NormativeRef {
            'standard' = "UEFI 2.10";
            volume = "Protocols";
            clause = "Sec. 12.9";
            normType = "shall";
        }
        doc /* The boot handoff structure shall validate framebuffer alignment, pixel format, stride, and a 64 MB size ceiling. */
    }

    requirement def <'VICTORIOS-VTY-001-02'> FramebufferBootHandoffLeaf02 {
        @NormativeRef {
            'standard' = "UEFI 2.10";
            volume = "Protocols";
            clause = "Sec. 12.9";
            normType = "shall";
        }
        doc /* The bootloader main unit shall provide status, GUID, ACPI table, console formatting, and scoped cleanup helpers before framebuffer handoff. */
    }

    requirement def <'VICTORIOS-VTY-001-03'> FramebufferGopSelectionLeaf03 {
        @NormativeRef {
            'standard' = "UEFI 2.10";
            volume = "Protocols";
            clause = "Sec. 12.9";
            normType = "shall";
        }
        doc /* The bootloader GOP unit shall query firmware graphics modes, select a 32-bit linear framebuffer, and clamp oversized apertures. */
    }

    requirement def <'VICTORIOS-VTY-002'> KernelFramebufferCapabilities {
        @NormativeRef {
            'standard' = "VICTORIOS-SEC";
            volume = "Microkernel";
            clause = "VICTORIOS-VTY-002";
            normType = "shall";
        }
        doc /* The microkernel shall expose validated framebuffer memory and keyboard port capabilities exclusively to the driver server. */
    }

    requirement def <'VICTORIOS-VTY-002-01'> KernelFramebufferCapabilitiesLeaf01 {
        @NormativeRef {
            'standard' = "VICTORIOS-SEC";
            volume = "IPC Protocol";
            clause = "VICTORIOS-VTY-002-01";
            normType = "shall";
        }
        doc /* The service protocol shall define driver framebuffer addresses and console control opcodes matching the system model. */
    }

    requirement def <'VICTORIOS-VTY-002-02'> KernelFramebufferCapabilitiesLeaf02 {
        @NormativeRef {
            'standard' = "VICTORIOS-SEC";
            volume = "Microkernel";
            clause = "VICTORIOS-VTY-002-02";
            normType = "shall";
        }
        doc /* The kernel startup shall register validated framebuffer memory and read-only metadata frames with uncached access. */
    }

    requirement def <'VICTORIOS-VTY-002-03'> KernelFramebufferCapabilitiesLeaf03 {
        @NormativeRef {
            'standard' = "VICTORIOS-SEC";
            volume = "Microkernel";
            clause = "VICTORIOS-VTY-002-03";
            normType = "shall";
        }
        doc /* The capability builder shall mint framebuffer frames and separate keyboard port capabilities solely into the driver server. */
    }

    requirement def <'VICTORIOS-VTY-003'> HalVirtualTerminalModules {
        @NormativeRef {
            'standard' = "ECMA-48";
            volume = "Control Functions";
            clause = "Sec. 5 / 8";
            normType = "shall";
        }
        doc /* The terminal hardware abstraction modules shall render glyphs, emulate escape sequences, and decode keyboard scancodes within static bounds. */
    }

    requirement def <'VICTORIOS-VTY-003-01'> HalVirtualTerminalModulesLeaf01 {
        @NormativeRef {
            'standard' = "VICTORIOS-SEC";
            volume = "HAL";
            clause = "VICTORIOS-VTY-003-01";
            normType = "shall";
        }
        doc /* The bitmap font table shall provide bounded 8x16 glyphs for printable ASCII characters with a deterministic fallback. */
    }

    requirement def <'VICTORIOS-VTY-003-02'> HalVirtualTerminalModulesLeaf02 {
        @NormativeRef {
            'standard' = "VICTORIOS-SEC";
            volume = "HAL";
            clause = "VICTORIOS-VTY-003-02";
            normType = "shall";
        }
        doc /* The framebuffer renderer shall pack 32-bit pixels while clipping every glyph, fill, and scroll inside surface bounds. */
    }

    requirement def <'VICTORIOS-VTY-003-03'> HalVirtualTerminalModulesLeaf03 {
        @NormativeRef {
            'standard' = "ECMA-48";
            volume = "Control Functions";
            clause = "Sec. 5 / 8";
            normType = "shall";
        }
        doc /* The terminal emulator shall process bounded VT100 control sequences, colour attributes, cursor motion, and scrolling using a RAM shadow grid. */
    }

    requirement def <'VICTORIOS-VTY-003-04'> HalVirtualTerminalModulesLeaf04 {
        @NormativeRef {
            'standard' = "IBM PS/2";
            volume = "Technical Reference";
            clause = "Scan Code Set 1";
            normType = "shall";
        }
        doc /* The keyboard driver shall decode UK Set 1 scancodes, ignore auxiliary bytes, and detect Copilot key events within bounded queues. */
    }

    requirement def <'VICTORIOS-VTY-004'> Ring3ConsoleIntegration {
        @NormativeRef {
            'standard' = "IEEE Std 1003.1-2024";
            volume = "XBD";
            clause = "Sec. 11";
            normType = "shall";
        }
        doc /* The Ring-3 servers shall mirror console output, merge keyboard and serial input, and expose terminal dimensions. */
    }

    requirement def <'VICTORIOS-VTY-004-01'> Ring3ConsoleIntegrationLeaf01 {
        @NormativeRef {
            'standard' = "IEEE Std 1003.1-2024";
            volume = "XBD";
            clause = "Sec. 11";
            normType = "shall";
        }
        doc /* The driver server shall mirror output to serial and framebuffer, merge keyboard input, and render Copilot diagnostics. */
    }

    requirement def <'VICTORIOS-VTY-004-02'> Ring3ConsoleIntegrationLeaf02 {
        @NormativeRef {
            'standard' = "VICTORIOS-SEC";
            volume = "Userspace";
            clause = "VICTORIOS-VTY-004-02";
            normType = "shall";
        }
        doc /* The filesystem server shall forward console poll, line mode, and window size requests to the driver server. */
    }

    requirement def <'VICTORIOS-VTY-004-03'> Ring3ConsoleIntegrationLeaf03 {
        @NormativeRef {
            'standard' = "IEEE Std 1003.1-2024";
            volume = "XSH";
            clause = "Sec. 2.4";
            normType = "shall";
        }
        doc /* The POSIX server shall route console readiness, terminal mode, and window size queries through the filesystem server. */
    }

    requirement def <'VICTORIOS-VTY-005'> WindowedToolingAndFuzzing {
        @NormativeRef {
            'standard' = "VICTORIOS-SEC";
            volume = "Verification";
            clause = "VICTORIOS-VTY-005";
            normType = "shall";
        }
        doc /* The tooling and fuzzing suites shall support windowed execution and test terminal parsers against malformed input. */
    }

    requirement def <'VICTORIOS-VTY-005-01'> WindowedToolingAndFuzzingLeaf01 {
        @NormativeRef {
            'standard' = "VICTORIOS-SEC";
            volume = "Tooling";
            clause = "VICTORIOS-VTY-005-01";
            normType = "shall";
        }
        doc /* The launch script shall provide windowed display flags for graphical execution while keeping headless serial as default. */
    }

    requirement def <'VICTORIOS-VTY-005-02'> WindowedToolingAndFuzzingLeaf02 {
        @NormativeRef {
            'standard' = "VICTORIOS-SEC";
            volume = "Verification";
            clause = "VICTORIOS-VTY-005-02";
            normType = "shall";
        }
        doc /* The core fuzzer shall exercise terminal escape parsing and keyboard scancode decoding under sanitiser instrumentation. */
    }
}
