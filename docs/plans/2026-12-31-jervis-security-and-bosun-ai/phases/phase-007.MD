# Phase 007: `e1000` `NIC` Disaggregation, Stateful `pf` & Hostile-`WAN` TCP/IP

[Back to Plan Index](../PLAN.md) | Previous: [Phase 006](./phase-006.MD) | Next: [Phase 008](./phase-008.MD)

## Metadata

| Field | Value |
| :--- | :--- |
| Phase | `007` |
| Title | `e1000` `NIC` Disaggregation, Stateful `pf` & Hostile-`WAN` TCP/IP |
| Covered Regions | `R7` |
| Prerequisite Phases | `006` |
| Assigned Requirement Deltas | `VICTORIOS-FW-001` (`-01..-02`), `VICTORIOS-FW-002` (`-01..-02`), `VICTORIOS-NET-002` (`-01..-03`) |
| Status | `PLANNED` |

## Objective

Split raw `E1000Nic.hpp` `MMIO` and `VT-d` `DMA` rings into a minimal, parser-free `nicdrv.elf` communicating across a bounded shared-memory ring with unprivileged `net.elf`. Maintain one universal `nicdrv.elf` datapath across all postures. Tier `NetFilter` (`pf`) defaults by preset: `custom` preserves conformance flows, and `workstation`/`aging_homelab` allow loopback plus outbound stateful flows. `internet_service` and `critical_infrastructure` enforce strict inbound plus outbound manifest-only default-deny. Harden `NetTcpEngine.hpp` and `NetIpUdp.hpp` for hostile-`WAN` floods and crafted fragments.

## Entry Criteria

- Phase `006` `SocketCapPolicy.hpp` and manifest confinement verified green.
- Baseline `tests/host/E1000NicTest.cpp`, `NetStackTest.cpp`, and `NetProtocolsTest.cpp` green.
- Confirm `TLC` `/tmp` isolation (`-Djava.io.tmpdir={tmpdir}`) before running `TcpSynCookie.tla`.

## Regions and Requirement Deltas

### Added Requirements (`ADD`)

| Requirement ID | Parent | Region | Verbatim `shall` Statement | Target File | Verification |
| :--- | :--- | :--- | :--- | :--- | :--- |
| `VICTORIOS-FW-001` | — | `R7` | The disaggregated NIC architecture shall isolate raw e1000 DMA rings inside nicdrv.elf across a bounded shared-memory ring. | `include/victorios/net/NicShmRing.hpp`, `userspace/nicdrv/NicDrvMain.cpp` | Parent trace |
| `VICTORIOS-FW-001-01` | `VICTORIOS-FW-001` | `R7` | The NicShmRing header shall validate bounded descriptor indices and frame lengths across shared memory without unbounded loops. | `include/victorios/net/NicShmRing.hpp` (`new`) | `unit`, `coverage`, `fuzz`, `ESBMC` |
| `VICTORIOS-FW-001-02` | `VICTORIOS-FW-001` | `R7` | The NIC driver server shall isolate e1000 MMIO and VT-d DMA rings from unprivileged network protocol parsers. | `userspace/nicdrv/NicDrvMain.cpp` (`new`) | `smoke`, `integration`, `security` |
| `VICTORIOS-FW-002` | — | `R7` | The network packet filter shall enforce default-deny stateful flow tracking, source-address validation, rate limiting, and manifest pinholes. | `include/victorios/net/NetFilter.hpp`, `userspace/net/NetSocketCapOps.cpp` | Parent trace |
| `VICTORIOS-FW-002-01` | `VICTORIOS-FW-002` | `R7` | The NetFilter header shall enforce default-deny stateful flows, drop bogon or spoofed packets, and police per-source token buckets. | `include/victorios/net/NetFilter.hpp` (`new`) | `unit`, `coverage`, `fuzz`, `Z3`, `ESBMC` |
| `VICTORIOS-FW-002-02` | `VICTORIOS-FW-002` | `R7` | The network socket capability unit shall bind manifest pinholes into NetFilter and reject unauthorised listener or outbound flows. | `userspace/net/NetSocketCapOps.cpp` (`new`) | `integration`, `security` |
| `VICTORIOS-NET-002` | — | `R7` | The hostile-WAN transport stack shall resist SYN floods, blind reset injection, overlapping IPv4 fragments, and ephemeral port prediction. | `include/victorios/net/NetSynCookie.hpp`, `include/victorios/net/NetTcpEngine.hpp`, `include/victorios/net/NetIpUdp.hpp` | Parent trace |
| `VICTORIOS-NET-002-01` | `VICTORIOS-NET-002` | `R7` | The NetSynCookie header shall issue stateless SipHash-2-4 SYN cookies under flood pressure and randomise ephemeral ports per RFC 6056. | `include/victorios/net/NetSynCookie.hpp` (`new`) | `unit`, `coverage`, `TLA+`, `ESBMC` |
| `VICTORIOS-NET-002-02` | `VICTORIOS-NET-002` | `R7` | The NetTcpEngine header shall enforce RFC 5961 challenge acknowledgements, bounded SACK pools, and stateless SYN-cookie handshakes. | `include/victorios/net/NetTcpEngine.hpp` (`modified`) | `unit`, `coverage`, `fuzz`, `TLA+` |
| `VICTORIOS-NET-002-03` | `VICTORIOS-NET-002` | `R7` | The NetIpUdp header shall drop overlapping IPv4 fragments, enforce path MTU discovery bounds, and cap reassembly memory pools. | `include/victorios/net/NetIpUdp.hpp` (`modified`) | `unit`, `coverage`, `fuzz` |

### Modified Requirements (`MODIFY`)

None. Existing `VICTORIOS-SRV-NET-001` stays preserved.

### Deprecated Requirements (`DEPRECATE`)

None.

## Model-First `SysML` v2 and `TCB` Deltas

- `models/sysml/requirements/net_security_reqs.sysml`: Add `VICTORIOS-FW-001..002`, `VICTORIOS-NET-002`, and all `7` leaves with direct `doc /* ... */` text and `@NormativeRef` citing `RFC 5961`, `RFC 6056`, and `RFC 1858`.
- `models/sysml/verification/net_security_verify.sysml`: Bind every leaf to its single file, proofs, fuzzers, and `tests/qemu/test_net_firewall.py`.
- `models/sysml/architecture/system.sysml`: Add `NicDriverServer` (`nicdrv.elf`) part wired to `NetServer` and `InitServer`; update `netDeps = "abi, crypto, sys, types"` in `ModuleDagSpec`.
- `verification/tcb_assumptions.md`: Add `userspace/nicdrv/NicDrvMain.cpp` and `userspace/net/NetSocketCapOps.cpp` under `VICTORIOS-TCB-005`.

## Implementation Work Packages

Use core `include/victorios/hal/E1000Nic.hpp` and `include/victorios/hal/IommuVtd.hpp` exclusively (zero `userspace/drivers/net/` dependencies).

| Work Package | Action / Requirement ID | Target File (`new`/`modified`) | Planned Symbols (`<= 10` total) | `@satisfies` Updates |
| :--- | :--- | :--- | :--- | :--- |
| `WP-007-01` | `ADD VICTORIOS-FW-001-01` | `include/victorios/net/NicShmRing.hpp` (`new`) | `NicShmSlot`, `NicShmRingHeader`, `ringPushFrame`, `ringPopFrame`, `validateSlotBounds` | Acquire/release atomics; zero unbounded loops. |
| `WP-007-02` | `ADD VICTORIOS-FW-001-02` | `userspace/nicdrv/NicDrvMain.cpp` (`new`) | `initE1000VtdRing`, `pumpRxToShm`, `pumpTxFromShm`, `main` | Parser-free hardware driver server. |
| `WP-007-03` | `ADD VICTORIOS-FW-002-01` | `include/victorios/net/NetFilter.hpp` (`new`) | `PfAction`, `PfRule`, `PfFlowEntry`, `TokenBucket`, `evaluatePacketFilter`, `isBogonOrSpoofed`, `bindManifestPinhole` | Default-deny stateful `pf` tiered by `PostureId`. |
| `WP-007-04` | `ADD VICTORIOS-FW-002-02` | `userspace/net/NetSocketCapOps.cpp` (`new`) | `registerSocketPinhole`, `removeSocketPinhole`, `checkSocketCapFlow` | Minimal hook from `NetMain.cpp` (`637` lines). |
| `WP-007-05` | `ADD VICTORIOS-NET-002-01` | `include/victorios/net/NetSynCookie.hpp` (`new`) | `computeSynCookie`, `verifySynCookie`, `selectRfc6056Port` | Uses `SipHash-2-4` from Phase `003`. |
| `WP-007-06` | `ADD VICTORIOS-NET-002-02` | `include/victorios/net/NetTcpEngine.hpp` (`modified`) | `checkRfc5961Challenge`, `handleSynCookieAck`, `insertBoundedSack` + existing symbols | Keep file `<= 800` lines (currently `578`). |
| `WP-007-07` | `ADD VICTORIOS-NET-002-03` | `include/victorios/net/NetIpUdp.hpp` (`modified`) | `rejectOverlappingFragment`, `enforcePmtudBounds`, `allocateBoundedReasm` + existing symbols | Keep file `<= 800` lines (currently `622`). |

## Verification, Formal Proof, and Regression Plan

| Discipline / Gate | Target / Command | Bound Requirements | Pass Criterion |
| :--- | :--- | :--- | :--- |
| `unit` | `tests/host/{NicShmRingTest,NetFilterTest,NetSynCookieTest,NetStackTest,NetProtocolsTest}.cpp` | `VICTORIOS-FW-001..002`, `NET-002` | Non-zero executed tests, zero failures. |
| `smoke` | `qemu_uefi_boot_test` | `VICTORIOS-FW-001-02` | `nicdrv.elf` and `net.elf` exchange loopback/e1000 frames cleanly. |
| `integration` / `security` | `tests/qemu/test_net_firewall.py` | `VICTORIOS-FW-001-02`, `002-02` | Unsolicited inbound, bogon spoof, overlapping fragment, and unauthorised egress packets drop cleanly. |
| `coverage` | `host_coverage_check` | All modified/new headers | Meets `>= 90% / 95% / 70%` floors. |
| `fuzz` | `tests/fuzz/FuzzRawEthernet.cpp` (`100000+` corpus inputs into `NetFilter` + `NetStack`) | `VICTORIOS-FW-001-01`, `002-01`, `NET-002-02..03` | Zero crashes, UB, or unsigned overflows under `ASan`/`UBSan`. |
| Formal Proof (`Z3` / `TLA+` / `ESBMC`) | `verification/smt/pf_default_deny_proof.py`, `verification/tla/TcpSynCookie.tla`, `verification/bmc/nic_shm_ring_bmc.cpp` | `VICTORIOS-FW-001-01`, `002-01`, `NET-002-01..02` | `Z3` proves default-deny non-bypass (`unsat`); `TLC` verifies SYN-cookie liveness; `ESBMC` vacuity probe fails. |
| `ste100` / `code-standards` / `dag` | `python3 tools/vanguard/vanguard.py {ste100,code-standards,dag} . build` | All phase files | Exit code `0`, zero violations. |
| `sysml-verify` | `python3 tools/vanguard/vanguard.py sysml-verify . build` | All repository leaves | Zero orphan code and green self-verification report. |
| Commit Report | `docs/reports/commits/YYYY-MM-DD-nicdrv-pf-wan-tcp.md` | Phase commit | Executive Summary, Mermaid and SVG visuals, LaTeX maths. |

- **11-Discipline Waivers:** `system`, `performance`, `resilience`, `usability`, and `accessibility` receive phase waivers pending Phase `008` encrypted transport and Phase `009` intrusion-tolerance end-to-end validation.

## Risks, Mitigations, and Rollback Strategy

| Risk | Impact | Mitigation |
| :--- | :--- | :--- |
| Extra IPC hop between `nicdrv.elf` and `net.elf` adds frame latency | Medium | Use lock-free single-producer single-consumer `NicShmRing` with batched doorbell wake-ups. |
| Strict `NetFilter` default-deny drops existing `POSIX` loopback/socket tests | High | Keep `custom` posture permitting existing conformance flows while strictly isolating `internet_service` and `critical_infrastructure`. |
| `100000`-input fuzz run slows down `host_sanitisers_and_fuzz_check` | Low | Run `5000` iterations in standard CI gate and `100000+` corpus replay in dedicated nightly/phase harness. |

- **Rollback Strategy:** Revert Phase `007` commits and restore direct `e1000` polling inside `net.elf`.

## Exit Criteria Checklist

- [ ] `models/sysml/requirements/net_security_reqs.sysml`, `net_security_verify.sysml`, `system.sysml`, and `tcb_assumptions.md` updated first.
- [ ] Zero external `userspace/drivers/` headers included anywhere in `nicdrv.elf` or `net.elf`.
- [ ] `pf_default_deny_proof.py`, `TcpSynCookie.tla`, and `nic_shm_ring_bmc.cpp` pass.
- [ ] `tests/qemu/test_net_firewall.py` and `FuzzRawEthernet.cpp` pass with zero crashes.
- [ ] `ctest --test-dir build --output-on-failure -j 8` and all Vanguard gates pass with exit code `0`.
- [ ] Commit engineering report saved under `docs/reports/commits/`.
