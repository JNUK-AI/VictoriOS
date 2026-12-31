package VictoriosIntrusionToleranceRequirements {
    doc /* Intrusion-tolerant Simplex worker containment, majority-voted policy gates, and forward-secure audit requirements. */
    private import VictoriosNormativeRef::*;

    requirement def <'VICTORIOS-INTRUSION-001'> IntrusionTolerantSupervisor {
        @NormativeRef {
            'standard' = "NIST SP 800-53";
            volume = "Resilience and Recovery";
            clause = "VICTORIOS-INTRUSION-001";
            normType = "shall";
        }
        doc /* The intrusion-tolerant supervisor shall contain faulted pre-authentication workers within 500 ms and gate live security policy mutations through majority voting. */
    }

    requirement def <'VICTORIOS-INTRUSION-001-01'> SimplexWorkerSupervisorHeaderReq {
        @NormativeRef {
            'standard' = "NIST SP 800-53";
            volume = "Fail-Safe Containment";
            clause = "SI-17 / SC-24";
            normType = "shall";
        }
        doc /* The SimplexWorkerSupervisor header shall stop trapped workers within 500 ms, zeroise ephemeral keys, quarantine suspect frames, and respawn verified pages. */
    }

    requirement def <'VICTORIOS-INTRUSION-001-02'> VotedSecurityGateHeaderReq {
        @NormativeRef {
            'standard' = "NIST SP 800-53";
            volume = "Policy Integrity";
            clause = "CM-3 / SI-7";
            normType = "shall";
        }
        doc /* The VotedSecurityGate header shall commit live firewall, posture, and trust-store mutations only after K-of-V majority agreement. */
    }

    requirement def <'VICTORIOS-INTRUSION-002'> ForwardSecureAuditSubsystem {
        @NormativeRef {
            'standard' = "NIST SP 800-53";
            volume = "Audit Integrity";
            clause = "VICTORIOS-INTRUSION-002";
            normType = "shall";
        }
        doc /* The forward-secure audit subsystem shall ratchet BLAKE3-HMAC epoch keys and expose structured security denial events through /proc/security. */
    }

    requirement def <'VICTORIOS-INTRUSION-002-01'> ForwardSecureAuditHeaderReq {
        @NormativeRef {
            'standard' = "NIST SP 800-53";
            volume = "Tamper-Evident Logging";
            clause = "AU-9";
            normType = "shall";
        }
        doc /* The ForwardSecureAudit header shall advance one-way BLAKE3-HMAC epoch chains and format single-line denial records without retroactive forgery. */
    }

    requirement def <'VICTORIOS-INTRUSION-002-02'> KernelSecurityAuditUnitReq {
        @NormativeRef {
            'standard' = "NIST SP 800-53";
            volume = "Audit Telemetry";
            clause = "AU-4 / AU-9";
            normType = "shall";
        }
        doc /* The kernel security audit unit shall expose /proc/security records and forward sealed log batches to authenticated remote drains. */
    }
}
