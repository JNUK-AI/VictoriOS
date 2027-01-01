package VictoriosSandboxRequirements {
    doc /* Capability sandboxing, pledge/unveil confinement, and manifest enforcement requirements. */
    private import VictoriosNormativeRef::*;

    requirement def <'VICTORIOS-MAC-001'> KernelMandatoryConfinement {
        @NormativeRef {
            'standard' = "POSIX.1-2024";
            volume = "Capability Sandboxing";
            clause = "VICTORIOS-MAC-001";
            normType = "shall";
        }
        doc /* The kernel mandatory confinement layer shall enforce irrevocable per-thread syscall bitmasks and monotonic capability-rights ceilings. */
    }

    requirement def <'VICTORIOS-MAC-001-01'> PledgePolicyHeader {
        @NormativeRef {
            'standard' = "NIST SP 800-53";
            volume = "Least Privilege";
            clause = "AC-6";
            normType = "shall";
        }
        doc /* The PledgePolicy header shall compute monotonic syscall promise intersections and attenuate capability rights across process transitions. */
    }

    requirement def <'VICTORIOS-MAC-001-03'> PledgeSyscallClassification {
        @NormativeRef {
            'standard' = "NIST SP 800-53";
            volume = "Least Privilege";
            clause = "AC-6 / CM-7";
            normType = "shall";
        }
        doc /* The PledgePolicy header shall classify every kernel system call into promise groups while rejecting privileged hardware operations when locked. */
    }

    requirement def <'VICTORIOS-MAC-001-02'> KernelPledgeEnforcement {
        @NormativeRef {
            'standard' = "NIST SP 800-53";
            volume = "Least Privilege";
            clause = "AC-6 / SC-39";
            normType = "shall";
        }
        doc /* The kernel pledge unit shall enforce irrevocable per-thread syscall bitmasks and capability ceilings across fork, execve, and IPC. */
    }

    requirement def <'VICTORIOS-MAC-002'> ServerPathAndSocketConfinement {
        @NormativeRef {
            'standard' = "POSIX.1-2024";
            volume = "Namespace Confinement";
            clause = "VICTORIOS-MAC-002";
            normType = "shall";
        }
        doc /* The filesystem and network servers shall confine processes to explicit path subtrees and attenuated socket endpoints. */
    }

    requirement def <'VICTORIOS-MAC-002-01'> UnveilTableHeader {
        @NormativeRef {
            'standard' = "POSIX.1-2024";
            volume = "Pathname Resolution";
            clause = "XBD Sec. 4.16";
            normType = "shall";
        }
        doc /* The UnveilTable header shall canonicalise path prefixes, enforce subtree permission bits, and block ambient root traversal once locked. */
    }

    requirement def <'VICTORIOS-MAC-002-02'> VfsUnveilEnforcement {
        @NormativeRef {
            'standard' = "POSIX.1-2024";
            volume = "VFS Confinement";
            clause = "AC-3 / Unveil";
            normType = "shall";
        }
        doc /* The VFS unveil unit shall validate caller subtree capabilities before resolving paths or following symbolic links. */
    }

    requirement def <'VICTORIOS-MAC-002-03'> SocketCapPolicyHeader {
        @NormativeRef {
            'standard' = "NIST SP 800-53";
            volume = "Network Confinement";
            clause = "SC-7 / AC-6";
            normType = "shall";
        }
        doc /* The SocketCapPolicy header shall restrict process sockets to declared protocols, bind addresses, port ranges, and traffic directions. */
    }

    requirement def <'VICTORIOS-MAC-002-04'> UnveilSymlinkChainReq {
        @NormativeRef {
            'standard' = "POSIX.1-2024";
            volume = "Pathname Resolution";
            clause = "XBD Sec. 4.16";
            normType = "shall";
        }
        doc /* The UnveilTable header shall lock subtree tables and validate every symbolic link hop against allowed rights. */
    }

    requirement def <'VICTORIOS-MAC-002-05'> VfsTwoPathUnveilReq {
        @NormativeRef {
            'standard' = "POSIX.1-2024";
            volume = "VFS Confinement";
            clause = "AC-3 / Unveil";
            normType = "shall";
        }
        doc /* The VFS unveil unit shall validate both source and target paths for symlink, rename, and link operations. */
    }

    requirement def <'VICTORIOS-MAC-003'> ManifestSpawnConfinement {
        @NormativeRef {
            'standard' = "NIST SP 800-53";
            volume = "Process Confinement";
            clause = "VICTORIOS-MAC-003";
            normType = "shall";
        }
        doc /* The process spawn pipeline shall apply capability, pledge, unveil, and socket ceilings from signed manifests before main executes. */
    }

    requirement def <'VICTORIOS-MAC-003-01'> ManifestConfineHeader {
        @NormativeRef {
            'standard' = "NIST SP 800-53";
            volume = "Policy Compilation";
            clause = "CM-7 / AC-6";
            normType = "shall";
        }
        doc /* The ManifestConfine header shall translate parsed application manifests into monotonic CNode, pledge, unveil, and socket ceilings. */
    }

    requirement def <'VICTORIOS-MAC-003-02'> InitManifestCeilings {
        @NormativeRef {
            'standard' = "NIST SP 800-53";
            volume = "System Supervision";
            clause = "AC-6(1)";
            normType = "shall";
        }
        doc /* The init server shall apply signed manifest capability and pledge ceilings before starting supervised Ring-3 system servers. */
    }

    requirement def <'VICTORIOS-MAC-003-03'> PosixSandboxSpawn {
        @NormativeRef {
            'standard' = "POSIX.1-2024";
            volume = "Process Spawn";
            clause = "posix_spawn / AC-6";
            normType = "shall";
        }
        doc /* The POSIX sandbox spawn unit shall lock pledge, unveil, and socket ceilings before entering user main. */
    }
}
