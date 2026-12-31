# Phase 007: e1000 Disaggregation, Stateful PF, and WAN TCP/IP Hardening

## Executive Summary

Phase 007 isolates raw `e1000` `MMIO` and `VT-d` `DMA` rings inside `nicdrv.elf` across a lock-free `NicShmRing` shared-memory transport. Unprivileged `net.elf` binds manifest pinholes into `NetFilter`, enforcing posture-tiered default-deny stateful filtering, bogon rejection, and token-bucket rate limiting. `NetSynCookie.hpp` delivers stateless `SipHash-2-4` `SYN` cookies and `RFC 6056` ephemeral port randomisation. `NetTcpEngine.hpp` and `NetIpUdp.hpp` add `RFC 5961` challenge `ACK` checks, bounded `SACK` pools, overlapping fragment drops, and `PMTUD` clamping.

## Disaggregated Network Architecture

The diagram shows the hardware isolation boundary between `nicdrv.elf` and protocol parsers inside `net.elf`.

```mermaid
flowchart LR
    Hw["e1000 NIC / VT-d DMA"] --> NicDrv["nicdrv.elf (Parser-Free)"]
    NicDrv <--> Ring["NicShmRing.hpp (64-Slot SPSC)"]
    Ring <--> Pf["NetFilter.hpp (Stateful PF / TokenBucket)"]
    Pf --> Tcp["NetTcpEngine.hpp (RFC 5961 / SYN Cookies)"]
    Pf --> Ip["NetIpUdp.hpp (No-Overlap / PMTUD)"]
    Cap["NetSocketCapOps.cpp"] --> Pf
```

## Mathematical Formulation

`NetSynCookie.hpp` issues a stateless 32-bit cookie from the four-tuple $T$ and coarse epoch bucket $e$ without allocating connection state.

$$
C(T,e)=\operatorname{SipHash}_{K}(T\Vert e)\bmod 2^{32}
$$

Under `ManifestDefaultDeny`, an inbound packet passes only when it is non-bogon and matches either an established flow or a rate-limited pinhole rule.

## Quantitative Footprint

The chart compares line counts for the three new Phase 007 networking headers. Every header stays well under the `800`-line Clean Code ceiling.

```mermaid
xychart-beta
    title "Phase 007 New Header Line Counts (max 800)"
    x-axis ["NicShmRing", "NetFilter", "NetSynCookie"]
    y-axis "Lines" 0 --> 280
    bar [150, 247, 103]
```

## Verification Summary

`pf_default_deny_proof.py` proves default-deny non-bypass, bogon drop, and rate limiting in `Z3`. `TcpSynCookie.tla` verifies stateless handshake safety against invalid `ACK`s. Three `ESBMC` harnesses pass with vacuity probes and zero new waivers. `FuzzRawEthernet.cpp` fuzzes `5000` raw frames under `ASan`, `UBSan`, and unsigned overflow checks. `qemu_net_firewall_test` confirms `nicdrv.elf` builds and live networking stays green.
