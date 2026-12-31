package BosunProgramRequirements {
    doc /* Offline bosun diagnostics advisor, verified configure gate, and airgapped installer requirements. */
    private import VictoriosNormativeRef::*;

    requirement def <'VICTORIOS-BOSUN-001'> BosunDiagnosticsAdvisor {
        @NormativeRef {
            'standard' = "NIST SP 800-53";
            volume = "Operator Diagnostics";
            clause = "VICTORIOS-BOSUN-001";
            normType = "shall";
        }
        doc /* The bosun diagnostics advisor shall explain hardware posture offline, stream loopback SSE answers, and update the console diagnostics overlay. */
    }

    requirement def <'VICTORIOS-BOSUN-001-01'> BosunBriefingHeaderReq {
        @NormativeRef {
            'standard' = "NIST SP 800-53";
            volume = "System Briefing";
            clause = "AU-6 / CA-7";
            normType = "shall";
        }
        doc /* The BosunBriefing header shall report CPUID features, ECC state, VT-d status, RAM floors in MB, and /proc/security explanations. */
    }

    requirement def <'VICTORIOS-BOSUN-001-02'> BosunAskClientReq {
        @NormativeRef {
            'standard' = "WHATWG HTML";
            volume = "Server-Sent Events";
            clause = "Sec. 9.2";
            normType = "shall";
        }
        doc /* The bosun ask client shall attach os_spec.json and read-only /proc slices and stream SSE answers from loopback herald.elf. */
    }

    requirement def <'VICTORIOS-BOSUN-001-03'> DriverBosunOverlayReq {
        @NormativeRef {
            'standard' = "NIST SP 800-53";
            volume = "Console Overlay";
            clause = "SI-4";
            normType = "shall";
        }
        doc /* The driver Bosun overlay unit shall render live posture, EDAC, redundancy, and security denial summaries on the diagnostics console. */
    }

    requirement def <'VICTORIOS-BOSUN-002'> BosunConfigurationPipeline {
        @NormativeRef {
            'standard' = "NIST SP 800-53";
            volume = "Change Control";
            clause = "VICTORIOS-BOSUN-002";
            normType = "shall";
        }
        doc /* The bosun configuration pipeline shall verify grammar-locked proposals before human confirmation and package airgapped USB installer images. */
    }

    requirement def <'VICTORIOS-BOSUN-002-01'> BosunConfigureGateHeaderReq {
        @NormativeRef {
            'standard' = "NIST SP 800-53";
            volume = "Human Confirmation";
            clause = "CM-3";
            normType = "shall";
        }
        doc /* The BosunConfigureGate header shall verify constrained proposals against invariant checks, print /etc diffs, and require console confirmation. */
    }

    requirement def <'VICTORIOS-BOSUN-002-02'> BosunMainUnitReq {
        @NormativeRef {
            'standard' = "POSIX.1-2024";
            volume = "Shell Utilities";
            clause = "Utility Syntax";
            normType = "shall";
        }
        doc /* The bosun main unit shall dispatch status, explain, ask, and configure commands under manifest confinement. */
    }

    requirement def <'VICTORIOS-BOSUN-002-03'> OfflineInstallerBuilderReq {
        @NormativeRef {
            'standard' = "UEFI 2.10";
            volume = "Airgapped Media";
            clause = "Sec. 13.3";
            normType = "shall";
        }
        doc /* The offline installer builder shall assemble a signed FAT32 ESP and Merkle-verified ext2 USB image with commit-matched GGUF weights. */
    }
}
