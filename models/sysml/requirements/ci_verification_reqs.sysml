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

    requirement def <'VICTORIOS-CI-001-03'> CmakeBuildFileLengthGate {
        @NormativeRef {
            'standard' = "VICTORIOS-SEC";
            volume = "Verification";
            clause = "VICTORIOS-CI-001-03";
            normType = "shall";
        }
        doc /* The CMake audit hook shall reject any project CMake file that exceeds 800 lines or suppresses the limit. */
    }

    requirement def <'VICTORIOS-CI-002'> BosunDatasetPipeline {
        @NormativeRef {
            'standard' = "VICTORIOS-SEC";
            volume = "Verification";
            clause = "VICTORIOS-CI-002";
            normType = "shall";
        }
        doc /* The dataset pipeline shall extract deterministic facts, synthesise oracle-filtered dialogues into untracked caches, and qualify fine-tuned models offline. */
    }

    requirement def <'VICTORIOS-CI-002-01'> TierADeterministicExtractor {
        @NormativeRef {
            'standard' = "VICTORIOS-SEC";
            volume = "Verification";
            clause = "VICTORIOS-CI-002-01";
            normType = "shall";
        }
        doc /* The Tier A extractor shall emit deterministic XCU contracts, quorum facts, and anti-Linux refusals within 2 s on CPU. */
    }

    requirement def <'VICTORIOS-CI-002-02'> TierBCachedSynthesiser {
        @NormativeRef {
            'standard' = "VICTORIOS-SEC";
            volume = "Verification";
            clause = "VICTORIOS-CI-002-02";
            normType = "shall";
        }
        doc /* The Tier B synthesiser shall hash source artefacts with SHA-256 and query the local Herald teacher on cache misses. */
    }

    requirement def <'VICTORIOS-CI-002-03'> TierBOracleFilter {
        @NormativeRef {
            'standard' = "VICTORIOS-SEC";
            volume = "Verification";
            clause = "VICTORIOS-CI-002-03";
            normType = "shall";
        }
        doc /* The oracle filter shall reject Tier B dialogues failing schema bounds, Z3 quorum invariants, or VictoriOS shell syntax. */
    }

    requirement def <'VICTORIOS-CI-002-04'> DatasetAssemblerAndQualGate {
        @NormativeRef {
            'standard' = "VICTORIOS-SEC";
            volume = "Verification";
            clause = "VICTORIOS-CI-002-04";
            normType = "shall";
        }
        doc /* The training assembler shall mix untracked shards, run QLoRA exports within 2.6 GB, and enforce offline qualification gates. */
    }
}
