# Phase 008: TLS 1.3, WireGuard, SSH, DNSSEC, and NTS

## Executive Summary

Phase 008 introduces a `17`-module acyclic dependency graph adding `include/victorios/tls/` with `tlsDeps = "abi, crypto, net, sys, types"`. `Tls13Engine.hpp` implements `RFC 8446` `TLS 1.3`-only handshakes using hybrid `X25519MLKEM768` and rejects legacy version downgrades. `X509DerVerifier.hpp` parses canonical `DER` certificates, rejects indefinite or non-minimal `BER` encodings, and validates `OCSP` and `SCT` proofs. `SshTransportAuth.hpp`, `DnssecResolver.hpp`, `NtsClient.hpp`, and `WireGuardNoise.hpp` pair with manifest-confined daemons `tlsd.elf`, `sshd.elf`, and `wg.elf`.

## Transport Security Architecture

The diagram shows the Ring-3 trust separation across encrypted transport daemons.

```mermaid
flowchart LR
    Net["net.elf / NetFilter"] --> Tls["Tls13Engine.hpp + X509DerVerifier.hpp"]
    Tls <--> Tlsd["tlsd.elf (PKU Key Broker)"]
    Net --> Dns["DnssecResolver.hpp (DoT/DoH)"]
    Net --> Nts["NtsClient.hpp (RFC 8915)"]
    Net --> Ssh["SshTransportAuth.hpp"]
    Ssh <--> Sshd["sshd.elf (Pledged Pre-Auth)"]
    Net --> Wg["WireGuardNoise.hpp (MAC1 Stealth)"]
    Wg <--> Wgd["wg.elf (L3 Tunnel)"]
```

## Mathematical Formulation

`Tls13Engine.hpp` derives its traffic keys from the hybrid shared secret combining classical `X25519` and post-quantum `ML-KEM-768` over the handshake transcript hash $H$.

$$
K_{\text{PRK}}=\operatorname{HKDF-Extract}(H,\operatorname{Combine}(ss_{\text{pq}},ss_{\text{dh}}))
$$

`WireGuardNoise.hpp` verifies `MAC1` in constant time before any key installation or reply emission.

## Quantitative Footprint

The chart compares line counts for the six new Phase 008 transport security headers. Every header stays well under the `800`-line Clean Code ceiling.

```mermaid
xychart-beta
    title "Phase 008 New Header Line Counts (max 800)"
    x-axis ["Tls13", "X509Der", "SshAuth", "Dnssec", "Nts", "WireGuard"]
    y-axis "Lines" 0 --> 280
    bar [259, 231, 160, 85, 127, 200]
```

## Verification Summary

`Tls13Handshake.tla` proves zero legacy version downgrade while `WireGuardNoise.tla` proves silent drops without `MAC1` authentication. Six `ESBMC` harnesses pass with vacuity probes and zero new waivers. Three new `libFuzzer` targets (`FuzzX509Tls.cpp`, `FuzzSshWire.cpp`, `FuzzDnsFrames.cpp`) run `5000` iterations each under `ASan`, `UBSan`, and unsigned overflow checks. `qemu_transport_security_test` verifies `tlsd.elf`, `sshd.elf`, and `wg.elf` build cleanly with live networking intact.
