package VictoriosNetSecurityRequirements {
    doc /* Disaggregated NIC driver, default-deny stateful packet filter, and hostile-WAN transport hardening requirements. */
    private import VictoriosNormativeRef::*;

    requirement def <'VICTORIOS-FW-001'> DisaggregatedNicArchitecture {
        @NormativeRef {
            'standard' = "NIST SP 800-53";
            volume = "Privilege Separation";
            clause = "VICTORIOS-FW-001";
            normType = "shall";
        }
        doc /* The disaggregated NIC architecture shall isolate raw e1000 DMA rings inside nicdrv.elf across a bounded shared-memory ring. */
    }

    requirement def <'VICTORIOS-FW-001-01'> NicShmRingHeaderReq {
        @NormativeRef {
            'standard' = "NIST SP 800-53";
            volume = "IPC Bounds";
            clause = "SC-39";
            normType = "shall";
        }
        doc /* The NicShmRing header shall validate bounded descriptor indices and frame lengths across shared memory without unbounded loops. */
    }

    requirement def <'VICTORIOS-FW-001-02'> NicDriverServerReq {
        @NormativeRef {
            'standard' = "NIST SP 800-53";
            volume = "DMA Isolation";
            clause = "SC-39 / SI-16";
            normType = "shall";
        }
        doc /* The NIC driver server shall isolate e1000 MMIO and VT-d DMA rings from unprivileged network protocol parsers. */
    }

    requirement def <'VICTORIOS-FW-002'> StatefulPacketFilter {
        @NormativeRef {
            'standard' = "RFC 1858";
            volume = "Packet Filtering";
            clause = "VICTORIOS-FW-002";
            normType = "shall";
        }
        doc /* The network packet filter shall enforce default-deny stateful flow tracking, source-address validation, rate limiting, and manifest pinholes. */
    }

    requirement def <'VICTORIOS-FW-002-01'> NetFilterHeaderReq {
        @NormativeRef {
            'standard' = "RFC 1858";
            volume = "Default Deny";
            clause = "Sec. 3 / BCP 38";
            normType = "shall";
        }
        doc /* The NetFilter header shall enforce default-deny stateful flows, drop bogon or spoofed packets, and police per-source token buckets. */
    }

    requirement def <'VICTORIOS-FW-002-02'> NetSocketCapOpsReq {
        @NormativeRef {
            'standard' = "NIST SP 800-53";
            volume = "Boundary Protection";
            clause = "SC-7";
            normType = "shall";
        }
        doc /* The network socket capability unit shall bind manifest pinholes into NetFilter and reject unauthorised listener or outbound flows. */
    }

    requirement def <'VICTORIOS-FW-002-03'> NetFilterFlowExpiryReq {
        @NormativeRef {
            'standard' = "RFC 1858";
            volume = "Flow State Lifecycle";
            clause = "Sec. 3 / BCP 38";
            normType = "shall";
        }
        doc /* The NetFilter evaluation path shall expire stale flow entries, reject non-TCP/UDP protocols, and bind manifest pinhole rules. */
    }

    requirement def <'VICTORIOS-NET-002'> HostileWanTransportHardening {
        @NormativeRef {
            'standard' = "RFC 5961";
            volume = "TCP/IP Security";
            clause = "VICTORIOS-NET-002";
            normType = "shall";
        }
        doc /* The hostile-WAN transport stack shall resist SYN floods, blind reset injection, overlapping IPv4 fragments, and ephemeral port prediction. */
    }

    requirement def <'VICTORIOS-NET-002-01'> NetSynCookieHeaderReq {
        @NormativeRef {
            'standard' = "RFC 6056";
            volume = "Port Randomisation";
            clause = "Sec. 3.3 / RFC 4987";
            normType = "shall";
        }
        doc /* The NetSynCookie header shall issue stateless SipHash-2-4 SYN cookies under flood pressure and randomise ephemeral ports per RFC 6056. */
    }

    requirement def <'VICTORIOS-NET-002-02'> NetTcpEngineHardeningReq {
        @NormativeRef {
            'standard' = "RFC 5961";
            volume = "Blind Reset Mitigation";
            clause = "Sec. 3 / Sec. 4";
            normType = "shall";
        }
        doc /* The NetTcpEngine header shall enforce RFC 5961 challenge acknowledgements, bounded SACK pools, and stateless SYN-cookie handshakes. */
    }

    requirement def <'VICTORIOS-NET-002-03'> NetIpUdpHardeningReq {
        @NormativeRef {
            'standard' = "RFC 1858";
            volume = "Fragment Security";
            clause = "Sec. 3 / RFC 1191";
            normType = "shall";
        }
        doc /* The NetIpUdp header shall drop overlapping IPv4 fragments, enforce path MTU discovery bounds, and cap reassembly memory pools. */
    }
}
