package HeraldProgramRequirements {
    doc /* Local CPU-only Herald inference service requirements (VICTORIOS-HERALD-001). */
    private import VictoriosNormativeRef::*;

    requirement def <'VICTORIOS-HERALD-001'> LocalHeraldInferenceService {
        @NormativeRef {
            'standard' = "NIST SP 800-53";
            volume = "Sandboxed Inference";
            clause = "VICTORIOS-HERALD-001";
            normType = "shall";
        }
        doc /* The local Herald inference service shall execute multi-threaded CPU Qwen 3.5 inference inside a loopback-only read-only capability sandbox. */
    }

    requirement def <'VICTORIOS-HERALD-001-01'> HostedCxxShimReq {
        @NormativeRef {
            'standard' = "POSIX.1-2024";
            volume = "Runtime Interfaces";
            clause = "ISO/IEC 14882:2024";
            normType = "shall";
        }
        doc /* The hosted C++23 runtime shim shall adapt pthread, mmap, dl_iterate_phdr, and thread-local destructors over in-tree libc.so. */
    }

    requirement def <'VICTORIOS-HERALD-001-02'> CpuHeraldEngineHeaderReq {
        @NormativeRef {
            'standard' = "ISO/IEC 14882:2024";
            volume = "CPU Inference";
            clause = "JSON Schema Draft-07";
            normType = "shall";
        }
        doc /* The CpuHeraldEngine header shall run CPUID-gated AVX2 or portable x86_64 inference with thirteen-keyword Draft-07 grammar locking. */
    }

    requirement def <'VICTORIOS-HERALD-001-03'> HeraldMainServerReq {
        @NormativeRef {
            'standard' = "NIST SP 800-53";
            volume = "Least Privilege";
            clause = "SC-7 / CM-7";
            normType = "shall";
        }
        doc /* The Herald server entry unit shall bind 127.0.0.1 loopback exclusively with read-only model unveil and zero execve capabilities. */
    }
}
