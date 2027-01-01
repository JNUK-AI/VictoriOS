package VictoriosTier8ReliabilityRequirements {
    doc /* Quantitative reliability and continuous-time Markov chain verification requirements for VictoriOS. */
    private import VictoriosNormativeRef::*;

    requirement def <'VICTORIOS-REL-008'> QuantitativeReliabilityCtmcVerification {
        @NormativeRef {
            'standard' = "IEC 61508-6";
            volume = "Annex B";
            clause = "CTMC / MTTDL";
            normType = "shall";
        }
        doc /* The verification harness shall prove EDAC and redundancy FIT bounds with an executable CTMC solver. */
    }

    requirement def <'VICTORIOS-REL-008-01'> ExactRationalCtmcSolver {
        @NormativeRef {
            'standard' = "IEC 61508-6";
            volume = "Annex B";
            clause = "Sec. B.3";
            normType = "shall";
        }
        doc /* The CTMC solver shall compute exact rational MTTDL and FIT bounds for SECDED words and redundancy groups. */
    }

    requirement def <'VICTORIOS-REL-008-02'> QuantitativeReliabilityGateAndTables {
        @NormativeRef {
            'standard' = "VICTORIOS-SEC";
            volume = "Verification";
            clause = "VICTORIOS-REL-008-02";
            normType = "shall";
        }
        doc /* The Tier T8 verifier shall run non-vacuity checks and verify generated handbook LaTeX tables during continuous integration. */
    }
}
