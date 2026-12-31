# Phase 008: `TLS 1.3`, `WireGuard`, `SSH`, `DNSSEC` & `NTS`

[Back to Plan Index](../PLAN.md) | Previous: [Phase 007](./phase-007.MD) | Next: [Phase 009](./phase-009.MD)

## Metadata

| Field | Value |
| :--- | :--- |
| Phase | `008` |
| Title | `TLS 1.3`, `WireGuard`, `SSH`, `DNSSEC` & `NTS` |
| Covered Regions | `R8` |
| Prerequisite Phases | `003`, `007` |
| Assigned Requirement Deltas | `VICTORIOS-TLS-001` (`-01..-03`), `VICTORIOS-TLS-002` (`-01..-02`), `VICTORIOS-TLS-003` (`-01..-02`), `VICTORIOS-WG-001` (`-01..-02`) |
| Status | `PLANNED` |

## Objective

Provide formally verified, post-quantum-hybrid encrypted transport, dark-port `WireGuard` overlay networking, privilege-separated `SSH`, validating encrypted naming (`DNSSEC` over `DoT`/`DoH`), and authenticated time (`NTS`, `RFC 8915`). Add the `17`th acyclic `ModuleDagSpec` module `tls` (`tlsDeps = "abi, crypto, net, sys, types"`).

## Entry Criteria

- Phase `003` cryptography suite (`MlKem768.hpp`, `Curve25519.hpp`, `ChaChaPoly1305.hpp`, `Aes256Gcm.hpp`, `P256RsaVerify.hpp`) verified green.
- Phase `007` disaggregated `nicdrv.elf`, `NetFilter.hpp`, and hardened TCP/IP verified green.
- Confirm `TLC` `/tmp` isolation (`-Djava.io.tmpdir={tmpdir}`) before running `Tls13Handshake.tla` and `WireGuardNoise.tla`.

## Regions and Requirement Deltas

### Added Requirements (`ADD`)

| Requirement ID | Parent | Region | Verbatim `shall` Statement | Target File | Verification |
| :--- | :--- | :--- | :--- | :--- | :--- |
| `VICTORIOS-TLS-001` | — | `R8` | The TLS 1.3 subsystem shall enforce hybrid post-quantum key exchange, strict DER certificate validation, and isolated private-key brokering. | `include/victorios/tls/Tls13Engine.hpp`, `include/victorios/tls/X509DerVerifier.hpp`, `userspace/tlsd/TlsKeyBrokerMain.cpp` | Parent trace |
| `VICTORIOS-TLS-001-01` | `VICTORIOS-TLS-001` | `R8` | The Tls13Engine header shall execute RFC 8446 TLS 1.3 handshakes with X25519MLKEM768 key exchange and zero legacy version downgrades. | `include/victorios/tls/Tls13Engine.hpp` (`new`) | `unit`, `coverage`, `fuzz`, `TLA+`, `ESBMC` |
| `VICTORIOS-TLS-001-02` | `VICTORIOS-TLS-001` | `R8` | The X509DerVerifier header shall parse canonical X.509 v3 DER certificates, reject general BER encodings, and verify OCSP and SCT proofs. | `include/victorios/tls/X509DerVerifier.hpp` (`new`) | `unit`, `coverage`, `fuzz`, `ESBMC` |
| `VICTORIOS-TLS-001-03` | `VICTORIOS-TLS-001` | `R8` | The TLS key broker server shall isolate PKU-protected private keys and sign handshake transcripts over capability IPC. | `userspace/tlsd/TlsKeyBrokerMain.cpp` (`new`) | `integration`, `security` |
| `VICTORIOS-TLS-002` | — | `R8` | The Secure Shell daemon shall separate pre-authentication parsing into an unprivileged child using Ed25519 and ChaCha20-Poly1305. | `include/victorios/tls/SshTransportAuth.hpp`, `userspace/sshd/SshdMain.cpp` | Parent trace |
| `VICTORIOS-TLS-002-01` | `VICTORIOS-TLS-002` | `R8` | The SshTransportAuth header shall execute Curve25519 key exchange, Ed25519 host authentication, and ChaCha20-Poly1305 packet encryption within bounded buffers. | `include/victorios/tls/SshTransportAuth.hpp` (`new`) | `unit`, `coverage`, `fuzz`, `ESBMC` |
| `VICTORIOS-TLS-002-02` | `VICTORIOS-TLS-002` | `R8` | The SSH daemon shall confine pre-authentication network parsing inside an unprivileged pledged child process before session elevation. | `userspace/sshd/SshdMain.cpp` (`new`) | `integration`, `security` |
| `VICTORIOS-TLS-003` | — | `R8` | The naming and clock clients shall authenticate DNS records with DNSSEC over encrypted transport and timestamps with NTS. | `include/victorios/net/DnssecResolver.hpp`, `include/victorios/net/NtsClient.hpp` | Parent trace |
| `VICTORIOS-TLS-003-01` | `VICTORIOS-TLS-003` | `R8` | The DnssecResolver header shall verify DNSSEC signature chains over encrypted DoT or DoH transport and reject bogus answers. | `include/victorios/net/DnssecResolver.hpp` (`new`) | `unit`, `coverage`, `fuzz`, `ESBMC` |
| `VICTORIOS-TLS-003-02` | `VICTORIOS-TLS-003` | `R8` | The NtsClient header shall authenticate NTP clock offsets via RFC 8915 TLS 1.3 key establishment and AEAD cookies. | `include/victorios/net/NtsClient.hpp` (`new`) | `unit`, `coverage`, `fuzz`, `ESBMC` |
| `VICTORIOS-WG-001` | — | `R8` | The WireGuard subsystem shall establish post-quantum-enhanced Noise_IKpsk2 Layer-3 tunnels and stealth-drop unauthenticated UDP probes. | `include/victorios/net/WireGuardNoise.hpp`, `userspace/wg/WgMain.cpp` | Parent trace |
| `VICTORIOS-WG-001-01` | `VICTORIOS-WG-001` | `R8` | The WireGuardNoise header shall execute Noise_IKpsk2 handshakes with ML-KEM-768 pre-shared keys, replay windows, and stealth MAC1 drops. | `include/victorios/net/WireGuardNoise.hpp` (`new`) | `unit`, `coverage`, `fuzz`, `TLA+`, `ESBMC` |
| `VICTORIOS-WG-001-02` | `VICTORIOS-WG-001` | `R8` | The WireGuard daemon shall route authenticated Layer-3 tunnel packets while dropping unauthenticated UDP packets silently. | `userspace/wg/WgMain.cpp` (`new`) | `integration`, `security` |

### Modified Requirements (`MODIFY`)

None.

### Deprecated Requirements (`DEPRECATE`)

None.

## Model-First `SysML` v2 and `TCB` Deltas

- `models/sysml/requirements/transport_security_reqs.sysml`: Add `VICTORIOS-TLS-001..003`, `VICTORIOS-WG-001`, and all `9` leaves with direct `doc /* ... */` text and `@NormativeRef` citing `RFC 8446`, `RFC 5280`, `RFC 6960`, `RFC 6962`, `RFC 8915`, `RFC 4035`, `RFC 4253`, and `Noise_IKpsk2`.
- `models/sysml/verification/transport_security_verify.sysml`: Bind every leaf to its single file, proofs, fuzzers, and `tests/qemu/test_transport_security.py`.
- `models/sysml/architecture/system.sysml`: Add `tlsDeps : String = "abi, crypto, net, sys, types"` to `ModuleDagSpec`; add `TlsKeyBrokerServer`, `SshServer`, and `WireGuardDaemon` parts wired inside `UserspaceServers`.
- `verification/tcb_assumptions.md`: No Ring-0 `TCB` expansion. Record `tlsd.elf`, `sshd.elf`, and `wg.elf` as manifest-confined Ring-3 daemons.

## Implementation Work Packages

Every daemon runs under its own Phase `006` signed `manifest.json` (`pledge`, `unveil`, and `SocketCapPolicy`). Zero legacy `TLS 1.2`/`1.1` or `BER` parsers enter the codebase.

| Work Package | Action / Requirement ID | Target File (`new`/`modified`) | Planned Symbols (`<= 10` total) | `@satisfies` Updates |
| :--- | :--- | :--- | :--- | :--- |
| `WP-008-01` | `ADD VICTORIOS-TLS-001-01` | `include/victorios/tls/Tls13Engine.hpp` (`new`) | `TlsState`, `TlsSession`, `clientHelloEncode`, `serverHelloProcess`, `deriveTrafficKeys`, `sealRecord`, `openRecord` | `X25519MLKEM768` only; reject legacy versions immediately. |
| `WP-008-02` | `ADD VICTORIOS-TLS-001-02` | `include/victorios/tls/X509DerVerifier.hpp` (`new`) | `DerSpan`, `ParsedCert`, `parseStrictDerCert`, `verifyOcspStaple`, `verifyCtSctList`, `verifyCertChain` | Reject non-canonical `BER` lengths and unknown critical extensions. |
| `WP-008-03` | `ADD VICTORIOS-TLS-001-03` | `userspace/tlsd/TlsKeyBrokerMain.cpp` (`new`) | `loadPkuProtectedKey`, `signTranscriptIpc`, `main` | Holds private keys inside `PKU` domain; zero direct network socket. |
| `WP-008-04` | `ADD VICTORIOS-TLS-002-01` | `include/victorios/tls/SshTransportAuth.hpp` (`new`) | `SshKexState`, `sshCurve25519Kex`, `sshEd25519HostSign`, `sshChachaSeal`, `sshChachaOpen` | Bounded packet lengths; constant-time MAC check. |
| `WP-008-05` | `ADD VICTORIOS-TLS-002-02` | `userspace/sshd/SshdMain.cpp` (`new`) | `spawnPreAuthChild`, `verifyAuthTokenIpc`, `elevateSession`, `main` | Pre-auth child has zero filesystem write or `execve` rights. |
| `WP-008-06` | `ADD VICTORIOS-TLS-003-01` | `include/victorios/net/DnssecResolver.hpp` (`new`) | `DnsRecordView`, `verifyDnskeyChain`, `validateRrsig`, `resolveDoTDoh` | Rejects unsigned downgrade or bogus `RRSIG`. |
| `WP-008-07` | `ADD VICTORIOS-TLS-003-02` | `include/victorios/net/NtsClient.hpp` (`new`) | `NtsCookieJar`, `runNtsKeTls13`, `buildNtsQuery`, `verifyNtsResponse` | Guards clock adjustments against rollback. |
| `WP-008-08` | `ADD VICTORIOS-WG-001-01` | `include/victorios/net/WireGuardNoise.hpp` (`new`) | `WgHandshake`, `wgVerifyMac1`, `wgNoiseInitiation`, `wgNoiseResponse`, `wgTransportSeal`, `wgTransportOpen` | Silent drop on invalid `MAC1`; sliding replay bitmap. |
| `WP-008-09` | `ADD VICTORIOS-WG-001-02` | `userspace/wg/WgMain.cpp` (`new`) | `handleUdpIngress`, `routeTunnelEgress`, `main` | Confined Ring-3 `wg.elf` daemon. |

## Verification, Formal Proof, and Regression Plan

| Discipline / Gate | Target / Command | Bound Requirements | Pass Criterion |
| :--- | :--- | :--- | :--- |
| `unit` | `tests/host/{Tls13EngineTest,X509DerVerifierTest,SshTransportAuthTest,DnssecResolverTest,NtsClientTest,WireGuardNoiseTest}.cpp` | `VICTORIOS-TLS-001..003`, `WG-001` | Wycheproof X.509 and protocol vectors pass (`0` failures). |
| `integration` / `security` | `tests/qemu/test_transport_security.py` | `VICTORIOS-TLS-001-03`, `002-02`, `WG-001-02` | Downgrade `TLS 1.2` rejected; unauthenticated `WireGuard` UDP gets zero reply bytes; `sshd` pre-auth child trapped on escalation probe. |
| `coverage` | `host_coverage_check` | All `6` new headers | Meets `>= 90% / 95% / 70%` floors. |
| `fuzz` | `tests/fuzz/{FuzzX509Tls,FuzzSshWire,FuzzDnsFrames}.cpp` | `VICTORIOS-TLS-001..003`, `WG-001-01` | `5000+` runs each under `ASan`/`UBSan`/unsigned overflow, zero crashes. |
| Formal Proof (`TLA+` / `ESBMC`) | `verification/tla/{Tls13Handshake,WireGuardNoise}.tla`, `verification/bmc/{x509_der,tls_record,ssh_wire,dnssec,nts,wg_noise}_bmc.cpp` | `VICTORIOS-TLS-001..003`, `WG-001-01` | `TLC` proves zero downgrade and zero unauthenticated key install; `ESBMC` vacuity probes fail. |
| `ste100` / `code-standards` / `dag` | `python3 tools/vanguard/vanguard.py {ste100,code-standards,dag} . build` | All phase files | Exit code `0`, `17`-module acyclic `ModuleDagSpec` verified. |
| `sysml-verify` | `python3 tools/vanguard/vanguard.py sysml-verify . build` | All repository leaves | Zero orphan code and green self-verification report. |
| Commit Report | `docs/reports/commits/YYYY-MM-DD-tls13-wireguard-ssh.md` | Phase commit | Executive Summary, Mermaid and SVG visuals, LaTeX maths. |

- **11-Discipline Waivers:** `smoke`, `system`, `performance`, `resilience`, `usability`, and `accessibility` receive phase waivers pending Phase `009` Simplex worker supervision and fault-injection tests.

## Risks, Mitigations, and Rollback Strategy

| Risk | Impact | Mitigation |
| :--- | :--- | :--- |
| `X.509` `DER` edge cases break valid public certificate chains | Medium | Test against Project Wycheproof and curated root bundles while keeping `BER` strictly rejected. |
| `tlsd.elf` IPC round-trip latency slows handshake rate | Low | Sign only the compact handshake hash transcript over `SharedIpcBuffer` (`<= 1` IPC call per handshake). |
| `TLC` state-space explosion on `Tls13Handshake.tla` | Medium | Bound concurrent sessions and nonce domain cleanly while keeping non-degenerate state checks green. |

- **Rollback Strategy:** Revert Phase `008` commits and remove `tlsDeps` from `ModuleDagSpec`; core OS boot and `XCU` remain unaffected.

## Exit Criteria Checklist

- [ ] `models/sysml/requirements/transport_security_reqs.sysml`, `transport_security_verify.sysml`, and `system.sysml` updated first.
- [ ] `python3 tools/vanguard/vanguard.py dag .` confirms acyclic `17`-module graph.
- [ ] `Tls13Handshake.tla`, `WireGuardNoise.tla`, and all `ESBMC` + `libFuzzer` harnesses pass.
- [ ] `tests/qemu/test_transport_security.py` confirms downgrade refusal and silent `WireGuard` drops.
- [ ] `ctest --test-dir build --output-on-failure -j 8` and all Vanguard gates pass with exit code `0`.
- [ ] Commit engineering report saved under `docs/reports/commits/`.
