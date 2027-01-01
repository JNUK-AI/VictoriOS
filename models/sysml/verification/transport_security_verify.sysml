package VictoriosTransportSecurityVerify {
    doc /* Verification cases tracing TLS 1.3, X.509 DER, SSH, DNSSEC, NTS, and WireGuard requirements. */
    private import VictoriosNormativeRef::*;
    private import VictoriosTransportSecurityRequirements::*;

    verification def TraceTls001 {
        doc /* Traces requirement VICTORIOS-TLS-001 to Tls13Engine.hpp, X509DerVerifier.hpp, and TlsKeyBrokerMain.cpp. */
        @VerificationTrace {
            requirementId = "VICTORIOS-TLS-001";
            subsystem = "TransportSecurity";
            status = "verified";
            targetPhase = "Phase 6";
            component = "include/victorios/tls/Tls13Engine.hpp, include/victorios/tls/X509DerVerifier.hpp, userspace/tlsd/TlsKeyBrokerMain.cpp";
            smtProof = "";
            bmcProof = "verification/bmc/tls_record_bmc.cpp";
            tlaModel = "verification/tla/Tls13Handshake.tla";
            runtimeTest = "tests/host/Tls13EngineTest.cpp";
        }
        objective {
            verify requirement req : Tls13Subsystem;
        }
    }

    verification def TraceTls00101 {
        doc /* Traces leaf requirement VICTORIOS-TLS-001-01 to Tls13Engine.hpp. */
        @VerificationTrace {
            requirementId = "VICTORIOS-TLS-001-01";
            parentRequirementId = "VICTORIOS-TLS-001";
            subsystem = "TransportSecurity";
            status = "verified";
            targetPhase = "Phase 6";
            component = "include/victorios/tls/Tls13Engine.hpp";
            smtProof = "";
            bmcProof = "verification/bmc/tls_record_bmc.cpp";
            tlaModel = "verification/tla/Tls13Handshake.tla";
            runtimeTest = "tests/host/Tls13EngineTest.cpp";
        }
        objective {
            verify requirement req : Tls13EngineHeaderReq;
        }
    }

    verification def TraceTls00102 {
        doc /* Traces leaf requirement VICTORIOS-TLS-001-02 to X509DerVerifier.hpp. */
        @VerificationTrace {
            requirementId = "VICTORIOS-TLS-001-02";
            parentRequirementId = "VICTORIOS-TLS-001";
            subsystem = "TransportSecurity";
            status = "verified";
            targetPhase = "Phase 6";
            component = "include/victorios/tls/X509DerVerifier.hpp";
            smtProof = "";
            bmcProof = "verification/bmc/x509_der_bmc.cpp";
            tlaModel = "";
            runtimeTest = "tests/host/X509DerVerifierTest.cpp";
        }
        objective {
            verify requirement req : X509DerVerifierHeaderReq;
        }
    }

    verification def TraceTls00103 {
        doc /* Traces leaf requirement VICTORIOS-TLS-001-03 to userspace/tlsd/TlsKeyBrokerMain.cpp. */
        @VerificationTrace {
            requirementId = "VICTORIOS-TLS-001-03";
            parentRequirementId = "VICTORIOS-TLS-001";
            subsystem = "TransportSecurity";
            status = "runtime";
            targetPhase = "Phase 6";
            component = "userspace/tlsd/TlsKeyBrokerMain.cpp";
            smtProof = "";
            bmcProof = "";
            tlaModel = "";
            runtimeTest = "tests/qemu/test_transport_security.py";
        }
        objective {
            verify requirement req : TlsKeyBrokerServerReq;
        }
    }

    verification def TraceTls00104 {
        doc /* Traces leaf requirement VICTORIOS-TLS-001-04 to Tls13Engine.hpp. */
        @VerificationTrace {
            requirementId = "VICTORIOS-TLS-001-04";
            parentRequirementId = "VICTORIOS-TLS-001";
            subsystem = "TransportSecurity";
            status = "verified";
            targetPhase = "Phase 6";
            component = "include/victorios/tls/Tls13Engine.hpp";
            smtProof = "";
            bmcProof = "verification/bmc/tls_record_bmc.cpp";
            tlaModel = "verification/tla/Tls13Handshake.tla";
            runtimeTest = "tests/host/Tls13EngineTest.cpp";
        }
        objective {
            verify requirement req : Tls13AuthenticatedHandshakeReq;
        }
    }

    verification def TraceTls002 {
        doc /* Traces requirement VICTORIOS-TLS-002 to SshTransportAuth.hpp and SshdMain.cpp. */
        @VerificationTrace {
            requirementId = "VICTORIOS-TLS-002";
            subsystem = "TransportSecurity";
            status = "verified";
            targetPhase = "Phase 6";
            component = "include/victorios/tls/SshTransportAuth.hpp, userspace/sshd/SshdMain.cpp";
            smtProof = "";
            bmcProof = "verification/bmc/ssh_wire_bmc.cpp";
            tlaModel = "";
            runtimeTest = "tests/host/SshTransportAuthTest.cpp";
        }
        objective {
            verify requirement req : SshDaemonSubsystem;
        }
    }

    verification def TraceTls00201 {
        doc /* Traces leaf requirement VICTORIOS-TLS-002-01 to SshTransportAuth.hpp. */
        @VerificationTrace {
            requirementId = "VICTORIOS-TLS-002-01";
            parentRequirementId = "VICTORIOS-TLS-002";
            subsystem = "TransportSecurity";
            status = "verified";
            targetPhase = "Phase 6";
            component = "include/victorios/tls/SshTransportAuth.hpp";
            smtProof = "";
            bmcProof = "verification/bmc/ssh_wire_bmc.cpp";
            tlaModel = "";
            runtimeTest = "tests/host/SshTransportAuthTest.cpp";
        }
        objective {
            verify requirement req : SshTransportAuthHeaderReq;
        }
    }

    verification def TraceTls00202 {
        doc /* Traces leaf requirement VICTORIOS-TLS-002-02 to userspace/sshd/SshdMain.cpp. */
        @VerificationTrace {
            requirementId = "VICTORIOS-TLS-002-02";
            parentRequirementId = "VICTORIOS-TLS-002";
            subsystem = "TransportSecurity";
            status = "runtime";
            targetPhase = "Phase 6";
            component = "userspace/sshd/SshdMain.cpp";
            smtProof = "";
            bmcProof = "";
            tlaModel = "";
            runtimeTest = "tests/qemu/test_transport_security.py";
        }
        objective {
            verify requirement req : SshDaemonServerReq;
        }
    }

    verification def TraceTls003 {
        doc /* Traces requirement VICTORIOS-TLS-003 to DnssecResolver.hpp and NtsClient.hpp. */
        @VerificationTrace {
            requirementId = "VICTORIOS-TLS-003";
            subsystem = "TransportSecurity";
            status = "verified";
            targetPhase = "Phase 6";
            component = "include/victorios/net/DnssecResolver.hpp, include/victorios/net/NtsClient.hpp";
            smtProof = "";
            bmcProof = "verification/bmc/dnssec_bmc.cpp";
            tlaModel = "";
            runtimeTest = "tests/host/DnssecResolverTest.cpp";
        }
        objective {
            verify requirement req : NamingAndClockClients;
        }
    }

    verification def TraceTls00301 {
        doc /* Traces leaf requirement VICTORIOS-TLS-003-01 to DnssecResolver.hpp. */
        @VerificationTrace {
            requirementId = "VICTORIOS-TLS-003-01";
            parentRequirementId = "VICTORIOS-TLS-003";
            subsystem = "TransportSecurity";
            status = "verified";
            targetPhase = "Phase 6";
            component = "include/victorios/net/DnssecResolver.hpp";
            smtProof = "";
            bmcProof = "verification/bmc/dnssec_bmc.cpp";
            tlaModel = "";
            runtimeTest = "tests/host/DnssecResolverTest.cpp";
        }
        objective {
            verify requirement req : DnssecResolverHeaderReq;
        }
    }

    verification def TraceTls00302 {
        doc /* Traces leaf requirement VICTORIOS-TLS-003-02 to NtsClient.hpp. */
        @VerificationTrace {
            requirementId = "VICTORIOS-TLS-003-02";
            parentRequirementId = "VICTORIOS-TLS-003";
            subsystem = "TransportSecurity";
            status = "verified";
            targetPhase = "Phase 6";
            component = "include/victorios/net/NtsClient.hpp";
            smtProof = "";
            bmcProof = "verification/bmc/nts_bmc.cpp";
            tlaModel = "";
            runtimeTest = "tests/host/NtsClientTest.cpp";
        }
        objective {
            verify requirement req : NtsClientHeaderReq;
        }
    }

    verification def TraceWg001 {
        doc /* Traces requirement VICTORIOS-WG-001 to WireGuardNoise.hpp and WgMain.cpp. */
        @VerificationTrace {
            requirementId = "VICTORIOS-WG-001";
            subsystem = "TransportSecurity";
            status = "verified";
            targetPhase = "Phase 6";
            component = "include/victorios/net/WireGuardNoise.hpp, userspace/wg/WgMain.cpp";
            smtProof = "";
            bmcProof = "verification/bmc/wg_noise_bmc.cpp";
            tlaModel = "verification/tla/WireGuardNoise.tla";
            runtimeTest = "tests/host/WireGuardNoiseTest.cpp";
        }
        objective {
            verify requirement req : WireGuardSubsystem;
        }
    }

    verification def TraceWg00101 {
        doc /* Traces leaf requirement VICTORIOS-WG-001-01 to WireGuardNoise.hpp. */
        @VerificationTrace {
            requirementId = "VICTORIOS-WG-001-01";
            parentRequirementId = "VICTORIOS-WG-001";
            subsystem = "TransportSecurity";
            status = "verified";
            targetPhase = "Phase 6";
            component = "include/victorios/net/WireGuardNoise.hpp";
            smtProof = "";
            bmcProof = "verification/bmc/wg_noise_bmc.cpp";
            tlaModel = "verification/tla/WireGuardNoise.tla";
            runtimeTest = "tests/host/WireGuardNoiseTest.cpp";
        }
        objective {
            verify requirement req : WireGuardNoiseHeaderReq;
        }
    }

    verification def TraceWg00102 {
        doc /* Traces leaf requirement VICTORIOS-WG-001-02 to userspace/wg/WgMain.cpp. */
        @VerificationTrace {
            requirementId = "VICTORIOS-WG-001-02";
            parentRequirementId = "VICTORIOS-WG-001";
            subsystem = "TransportSecurity";
            status = "runtime";
            targetPhase = "Phase 6";
            component = "userspace/wg/WgMain.cpp";
            smtProof = "";
            bmcProof = "";
            tlaModel = "";
            runtimeTest = "tests/qemu/test_transport_security.py";
        }
        objective {
            verify requirement req : WireGuardDaemonServerReq;
        }
    }
}
