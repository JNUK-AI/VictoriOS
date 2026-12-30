package VictoriosCiVerificationRequirements {
    doc /* Offline pinned container runner and parallel CTest scheduling requirements for VictoriOS. */
    private import VictoriosNormativeRef::*;

    requirement def <'VICTORIOS-CI-001'> VerificationHarnessAndParallelGates {
        @NormativeRef {
            'standard' = "VICTORIOS-SEC";
            volume = "Verification";
            clause = "VICTORIOS-CI-001";
            normType = "shall";
        }
        doc /* The verification harness shall execute pinned offline container builds and race-free parallel CTest quality gates. */
    }

    requirement def <'VICTORIOS-CI-001-01'> PinnedOfflineContainerRunner {
        @NormativeRef {
            'standard' = "VICTORIOS-SEC";
            volume = "Verification";
            clause = "VICTORIOS-CI-001-01";
            normType = "shall";
        }
        doc /* The container runner shall enforce digest-pinned offline Podman execution and resolve bounded parallel CTest job counts. */
    }

    requirement def <'VICTORIOS-CI-001-02'> ParallelCtestGateScheduling {
        @NormativeRef {
            'standard' = "VICTORIOS-SEC";
            volume = "Verification";
            clause = "VICTORIOS-CI-001-02";
            normType = "shall";
        }
        doc /* The CMake test configuration shall declare gate dependencies, QEMU resource locks, and multi-core processor slots for parallel CTest execution. */
    }
}
