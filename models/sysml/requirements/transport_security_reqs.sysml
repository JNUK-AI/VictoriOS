package VictoriosTransportSecurityRequirements {
    doc /* TLS 1.3, X.509 DER, SSH, DNSSEC, NTS, and WireGuard Noise_IKpsk2 transport security requirements. */
    private import VictoriosNormativeRef::*;

    requirement def <'VICTORIOS-TLS-001'> Tls13Subsystem {
        @NormativeRef {
            'standard' = "RFC 8446";
            volume = "Transport Security";
            clause = "VICTORIOS-TLS-001";
            normType = "shall";
        }
        doc /* The TLS 1.3 subsystem shall enforce hybrid post-quantum key exchange, strict DER certificate validation, and isolated private-key brokering. */
    }

    requirement def <'VICTORIOS-TLS-001-01'> Tls13EngineHeaderReq {
        @NormativeRef {
            'standard' = "RFC 8446";
            volume = "Handshake Protocol";
            clause = "Sec. 4";
            normType = "shall";
        }
        doc /* The Tls13Engine header shall execute RFC 8446 TLS 1.3 handshakes with X25519MLKEM768 key exchange and zero legacy version downgrades. */
    }

    requirement def <'VICTORIOS-TLS-001-02'> X509DerVerifierHeaderReq {
        @NormativeRef {
            'standard' = "RFC 5280";
            volume = "Certificate Validation";
            clause = "Sec. 4 / RFC 6960 / RFC 6962";
            normType = "shall";
        }
        doc /* The X509DerVerifier header shall parse canonical X.509 v3 DER certificates, reject general BER encodings, and verify OCSP and SCT proofs. */
    }

    requirement def <'VICTORIOS-TLS-001-03'> TlsKeyBrokerServerReq {
        @NormativeRef {
            'standard' = "RFC 8446";
            volume = "Key Isolation";
            clause = "Sec. 4.4.3";
            normType = "shall";
        }
        doc /* The TLS key broker server shall isolate PKU-protected private keys and sign handshake transcripts over capability IPC. */
    }

    requirement def <'VICTORIOS-TLS-001-04'> Tls13AuthenticatedHandshakeReq {
        @NormativeRef {
            'standard' = "RFC 8446";
            volume = "Handshake Authentication";
            clause = "Sec. 4.4 / Sec. 5.2";
            normType = "shall";
        }
        doc /* The Tls13Engine header shall verify peer certificates, CertificateVerify signatures, and Finished tags before activating application record keys. */
    }

    requirement def <'VICTORIOS-TLS-002'> SshDaemonSubsystem {
        @NormativeRef {
            'standard' = "RFC 4253";
            volume = "Secure Shell";
            clause = "VICTORIOS-TLS-002";
            normType = "shall";
        }
        doc /* The Secure Shell daemon shall separate pre-authentication parsing into an unprivileged child using Ed25519 and ChaCha20-Poly1305. */
    }

    requirement def <'VICTORIOS-TLS-002-01'> SshTransportAuthHeaderReq {
        @NormativeRef {
            'standard' = "RFC 4253";
            volume = "SSH Transport";
            clause = "Sec. 6 / Sec. 8";
            normType = "shall";
        }
        doc /* The SshTransportAuth header shall execute Curve25519 key exchange, Ed25519 host authentication, and ChaCha20-Poly1305 packet encryption within bounded buffers. */
    }

    requirement def <'VICTORIOS-TLS-002-02'> SshDaemonServerReq {
        @NormativeRef {
            'standard' = "RFC 4253";
            volume = "Privilege Separation";
            clause = "Sec. 9";
            normType = "shall";
        }
        doc /* The SSH daemon shall confine pre-authentication network parsing inside an unprivileged pledged child process before session elevation. */
    }

    requirement def <'VICTORIOS-TLS-003'> NamingAndClockClients {
        @NormativeRef {
            'standard' = "RFC 4035";
            volume = "DNSSEC and NTS";
            clause = "VICTORIOS-TLS-003";
            normType = "shall";
        }
        doc /* The naming and clock clients shall authenticate DNS records with DNSSEC over encrypted transport and timestamps with NTS. */
    }

    requirement def <'VICTORIOS-TLS-003-01'> DnssecResolverHeaderReq {
        @NormativeRef {
            'standard' = "RFC 4035";
            volume = "DNSSEC Validation";
            clause = "Sec. 5";
            normType = "shall";
        }
        doc /* The DnssecResolver header shall verify DNSSEC signature chains over encrypted DoT or DoH transport and reject bogus answers. */
    }

    requirement def <'VICTORIOS-TLS-003-02'> NtsClientHeaderReq {
        @NormativeRef {
            'standard' = "RFC 8915";
            volume = "Authenticated Time";
            clause = "Sec. 4 / Sec. 5";
            normType = "shall";
        }
        doc /* The NtsClient header shall authenticate NTP clock offsets via RFC 8915 TLS 1.3 key establishment and AEAD cookies. */
    }

    requirement def <'VICTORIOS-WG-001'> WireGuardSubsystem {
        @NormativeRef {
            'standard' = "Noise_IKpsk2";
            volume = "Overlay Tunnel";
            clause = "VICTORIOS-WG-001";
            normType = "shall";
        }
        doc /* The WireGuard subsystem shall establish post-quantum-enhanced Noise_IKpsk2 Layer-3 tunnels and stealth-drop unauthenticated UDP probes. */
    }

    requirement def <'VICTORIOS-WG-001-01'> WireGuardNoiseHeaderReq {
        @NormativeRef {
            'standard' = "Noise_IKpsk2";
            volume = "Handshake and AEAD";
            clause = "Sec. 5";
            normType = "shall";
        }
        doc /* The WireGuardNoise header shall execute Noise_IKpsk2 handshakes with ML-KEM-768 pre-shared keys, replay windows, and stealth MAC1 drops. */
    }

    requirement def <'VICTORIOS-WG-001-02'> WireGuardDaemonServerReq {
        @NormativeRef {
            'standard' = "Noise_IKpsk2";
            volume = "Tunnel Routing";
            clause = "Sec. 5.4";
            normType = "shall";
        }
        doc /* The WireGuard daemon shall route authenticated Layer-3 tunnel packets while dropping unauthenticated UDP packets silently. */
    }
}
