package VictoriosCxxAbiRequirements {
    doc /* Hosted C++23 ABI ceilings, thread destructor registry, program-header traversal, and memory-advice requirements. */
    private import VictoriosNormativeRef::*;

    requirement def <'VICTORIOS-CXXABI-001'> HostedAbiResourceCeilings {
        @NormativeRef {
            'standard' = "VICTORIOS-ABI";
            volume = "Microkernel";
            clause = "VICTORIOS-CXXABI-001";
            normType = "shall";
        }
        doc /* The hosted ABI boundary shall enforce a 256 MB executable image ceiling, dynamic boot staging, and a 70.37 TB default virtual address limit. */
    }

    requirement def <'VICTORIOS-CXXABI-001-01'> HostedAbiResourceCeilingsLeaf01 {
        @NormativeRef {
            'standard' = "VICTORIOS-ABI";
            volume = "Microkernel";
            clause = "VICTORIOS-CXXABI-001-01";
            normType = "shall";
        }
        doc /* The syscall ABI constants shall define a 256 MB executable image ceiling, a 4 MB staging fallback, and a 70.37 TB virtual address limit. */
    }

    requirement def <'VICTORIOS-CXXABI-001-02'> HostedAbiResourceCeilingsLeaf02 {
        @NormativeRef {
            'standard' = "VICTORIOS-ABI";
            volume = "Microkernel";
            clause = "VICTORIOS-CXXABI-001-02";
            normType = "shall";
        }
        doc /* The image execution helpers shall select dynamic boot staging capacity up to 256 MB from free memory with a 4 MB static fallback. */
    }

    requirement def <'VICTORIOS-CXXABI-001-03'> HostedAbiResourceCeilingsLeaf03 {
        @NormativeRef {
            'standard' = "POSIX.1-2024";
            volume = "System Interfaces";
            clause = "execve";
            normType = "shall";
        }
        doc /* The process execution validator shall reject images smaller than 2 B or larger than the 256 MB ABI ceiling. */
    }

    requirement def <'VICTORIOS-CXXABI-001-04'> HostedAbiResourceCeilingsLeaf04 {
        @NormativeRef {
            'standard' = "VICTORIOS-ABI";
            volume = "Virtual Memory";
            clause = "VmMap";
            normType = "shall";
        }
        doc /* The anonymous mapping routine shall accept single mapping requests up to the 70.37 TB user virtual arena ceiling. */
    }

    requirement def <'VICTORIOS-CXXABI-002'> PerThreadTlsDestructorRegistry {
        @NormativeRef {
            'standard' = "Itanium C++ ABI";
            volume = "Runtime";
            clause = "Sec. 3.3.7";
            normType = "shall";
        }
        doc /* The C runtime shall register and execute per-thread destructors in reverse registration order before thread or process exit. */
    }

    requirement def <'VICTORIOS-CXXABI-002-01'> PerThreadTlsDestructorRegistryLeaf01 {
        @NormativeRef {
            'standard' = "ISO/IEC 14882:2024";
            volume = "Core Language";
            clause = "Sec. 6.9.3.4";
            normType = "shall";
        }
        doc /* The thread destructor registry shall store up to 64 callbacks, execute entries in reverse order, and filter shared-object tokens. */
    }

    requirement def <'VICTORIOS-CXXABI-002-02'> PerThreadTlsDestructorRegistryLeaf02 {
        @NormativeRef {
            'standard' = "System V AMD64 ABI";
            volume = "TLS";
            clause = "Variant 2";
            normType = "shall";
        }
        doc /* The thread control block shall embed a per-thread destructor registry while preserving fixed self-pointer and stack-canary offsets. */
    }

    requirement def <'VICTORIOS-CXXABI-002-03'> PerThreadTlsDestructorRegistryLeaf03 {
        @NormativeRef {
            'standard' = "Itanium C++ ABI";
            volume = "Runtime";
            clause = "Sec. 3.3.7";
            normType = "shall";
        }
        doc /* The runtime exit module shall export `__cxa_thread_atexit_impl` and drain calling-thread destructors before global exit callbacks run. */
    }

    requirement def <'VICTORIOS-CXXABI-002-04'> PerThreadTlsDestructorRegistryLeaf04 {
        @NormativeRef {
            'standard' = "ISO/IEC 14882:2024";
            volume = "Core Language";
            clause = "Sec. 6.9.3.4";
            normType = "shall";
        }
        doc /* The thread exit routine shall drain per-thread C++ destructors before thread-specific data cleanup and control-block release. */
    }

    requirement def <'VICTORIOS-CXXABI-003'> ElfPhdrAndUnwindIntrospection {
        @NormativeRef {
            'standard' = "System V AMD64 ABI";
            volume = "Object Files";
            clause = "Sec. 5";
            normType = "shall";
        }
        doc /* The C library and runtime linker shall expose ELF64 headers, `dl_iterate_phdr` traversal, and shared-object unload destructor cleanup. */
    }

    requirement def <'VICTORIOS-CXXABI-003-01'> ElfPhdrAndUnwindIntrospectionLeaf01 {
        @NormativeRef {
            'standard' = "Linux Standard Base";
            volume = "Core";
            clause = "PT_GNU_EH_FRAME";
            normType = "shall";
        }
        doc /* The ELF64 header module shall define GNU exception-frame and stack segment constants and locate unwind program headers. */
    }

    requirement def <'VICTORIOS-CXXABI-003-02'> ElfPhdrAndUnwindIntrospectionLeaf02 {
        @NormativeRef {
            'standard' = "System V AMD64 ABI";
            volume = "Program Loading";
            clause = "Sec. 5.1";
            normType = "shall";
        }
        doc /* The program-header walk module shall compute static position-independent load biases, validate header spans, and match loaded segment addresses. */
    }

    requirement def <'VICTORIOS-CXXABI-003-03'> ElfPhdrAndUnwindIntrospectionLeaf03 {
        @NormativeRef {
            'standard' = "System V AMD64 ABI";
            volume = "Object Files";
            clause = "Sec. 4";
            normType = "shall";
        }
        doc /* Header `elf.h` shall define standard 64-bit ELF structure layouts, relocation constants, and GNU program-header tags. */
    }

    requirement def <'VICTORIOS-CXXABI-003-04'> ElfPhdrAndUnwindIntrospectionLeaf04 {
        @NormativeRef {
            'standard' = "Linux Standard Base";
            volume = "Dynamic Linking";
            clause = "dl_iterate_phdr";
            normType = "shall";
        }
        doc /* Header `link.h` shall declare the shared-object program-header record and the `dl_iterate_phdr` traversal callback interface. */
    }

    requirement def <'VICTORIOS-CXXABI-003-05'> ElfPhdrAndUnwindIntrospectionLeaf05 {
        @NormativeRef {
            'standard' = "Linux Standard Base";
            volume = "Dynamic Linking";
            clause = "dl_phdr_info";
            normType = "shall";
        }
        doc /* The loader state snapshot shall track monotonic module addition and removal counters for unwind cache invalidation. */
    }

    requirement def <'VICTORIOS-CXXABI-003-06'> ElfPhdrAndUnwindIntrospectionLeaf06 {
        @NormativeRef {
            'standard' = "Linux Standard Base";
            volume = "Dynamic Linking";
            clause = "dl_iterate_phdr";
            normType = "shall";
        }
        doc /* The program-header iterator shall traverse active dynamic objects or static auxiliary headers and stop on non-zero callback results. */
    }

    requirement def <'VICTORIOS-CXXABI-003-07'> ElfPhdrAndUnwindIntrospectionLeaf07 {
        @NormativeRef {
            'standard' = "Itanium C++ ABI";
            volume = "Runtime";
            clause = "Sec. 3.3.7";
            normType = "shall";
        }
        doc /* The dynamic unloader shall drain matching thread-local destructors and increment removal counters before unmapping shared-object segments. */
    }

    requirement def <'VICTORIOS-CXXABI-004'> MemoryAdviceAndAbiVerification {
        @NormativeRef {
            'standard' = "VICTORIOS-ABI";
            volume = "Libc Extensions";
            clause = "madvise";
            normType = "shall";
        }
        doc /* The memory-advice interface and verification suites shall validate `madvise` arguments, fuzz hosted ABI helpers, and verify runtime execution. */
    }

    requirement def <'VICTORIOS-CXXABI-004-01'> MemoryAdviceAndAbiVerificationLeaf01 {
        @NormativeRef {
            'standard' = "VICTORIOS-ABI";
            volume = "Libc Extensions";
            clause = "madvise";
            normType = "shall";
        }
        doc /* The memory-advice validator shall check 4 kB page alignment, canonical range bounds, and supported `MADV` advice codes. */
    }

    requirement def <'VICTORIOS-CXXABI-004-02'> MemoryAdviceAndAbiVerificationLeaf02 {
        @NormativeRef {
            'standard' = "VICTORIOS-ABI";
            volume = "Libc Extensions";
            clause = "madvise";
            normType = "shall";
        }
        doc /* The `madvise` wrapper shall return zero for valid memory-advice ranges and set `EINVAL` when validation fails. */
    }

    requirement def <'VICTORIOS-CXXABI-004-03'> MemoryAdviceAndAbiVerificationLeaf03 {
        @NormativeRef {
            'standard' = "VICTORIOS-SEC";
            volume = "Verification";
            clause = "Fuzzing";
            normType = "shall";
        }
        doc /* The core fuzzer shall test thread destructor registries, program-header walkers, and memory-advice validators under sanitiser instrumentation. */
    }

    requirement def <'VICTORIOS-CXXABI-005'> NativeHostedCxxRuntime {
        @NormativeRef {
            'standard' = "ISO/IEC 14882:2024";
            volume = "Language Support";
            clause = "Sec. 17";
            normType = "shall";
        }
        doc /* The native C++23 runtime shall supply allocation, streams, and filesystem adapters over in-tree libc for hosted applications. */
    }

    requirement def <'VICTORIOS-CXXABI-005-01'> NativeHostedCxxRuntimeLeaf01 {
        @NormativeRef {
            'standard' = "ISO/IEC 14882:2024";
            volume = "Dynamic Memory";
            clause = "Sec. 17.6";
            normType = "shall";
        }
        doc /* The core C++23 runtime shall provide dynamic allocation operators over in-tree libc. */
    }

    requirement def <'VICTORIOS-CXXABI-005-02'> NativeHostedCxxRuntimeLeaf02 {
        @NormativeRef {
            'standard' = "ISO/IEC 14882:2024";
            volume = "Input/Output";
            clause = "Sec. 31";
            normType = "shall";
        }
        doc /* The C++23 stream runtime shall provide C-locale facets, stream base methods, and standard stream objects over standard descriptors. */
    }

    requirement def <'VICTORIOS-CXXABI-005-03'> NativeHostedCxxRuntimeLeaf03 {
        @NormativeRef {
            'standard' = "ISO/IEC 14882:2024";
            volume = "Filesystem";
            clause = "Sec. 31.12";
            normType = "shall";
        }
        doc /* The C++23 filesystem adapter shall implement path normalisation, directory creation, canonical resolution, and status queries over POSIX calls. */
    }

    requirement def <'VICTORIOS-CXXABI-005-04'> NativeHostedCxxRuntimeLeaf04 {
        @NormativeRef {
            'standard' = "VICTORIOS-SEC";
            volume = "Verification";
            clause = "Integration";
            normType = "shall";
        }
        doc /* The QEMU integration suite shall verify non-interactive and interactive execution of `vsh` and `vtop` inside VictoriOS. */
    }

    requirement def <'VICTORIOS-CXXABI-005-05'> NativeHostedCxxRuntimeLeaf05 {
        @NormativeRef {
            'standard' = "ISO/IEC 14882:2024";
            volume = "Dynamic Memory";
            clause = "Sec. 17.6";
            normType = "shall";
        }
        doc /* The core C++23 runtime shall provide deallocation operators and pure-virtual traps over in-tree libc. */
    }

    requirement def <'VICTORIOS-CXXABI-005-06'> NativeHostedCxxRuntimeLeaf06 {
        @NormativeRef {
            'standard' = "ISO/IEC 14882:2024";
            volume = "Diagnostics";
            clause = "Sec. 19.5";
            normType = "shall";
        }
        doc /* The core C++23 runtime shall provide initialisation guards, error categories, and formatting helpers over in-tree libc. */
    }
}
