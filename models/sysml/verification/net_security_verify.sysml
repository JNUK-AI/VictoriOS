package VictoriosNetSecurityVerify {
    doc /* Verification cases tracing NIC disaggregation, stateful packet filtering, and hostile-WAN TCP/IP requirements. */
    private import VictoriosNormativeRef::*;
    private import VictoriosNetSecurityRequirements::*;

    verification def TraceFw001 {
        doc /* Traces requirement VICTORIOS-FW-001 to NicShmRing.hpp and NicDrvMain.cpp. */
        @VerificationTrace {
            requirementId = "VICTORIOS-FW-001";
            subsystem = "Network";
            status = "verified";
            targetPhase = "Phase 6";
            component = "include/victorios/net/NicShmRing.hpp, userspace/nicdrv/NicDrvMain.cpp";
            smtProof = "";
            bmcProof = "verification/bmc/nic_shm_ring_bmc.cpp";
            tlaModel = "";
            runtimeTest = "tests/host/NicShmRingTest.cpp";
        }
        objective {
            verify requirement req : DisaggregatedNicArchitecture;
        }
    }

    verification def TraceFw00101 {
        doc /* Traces leaf requirement VICTORIOS-FW-001-01 to NicShmRing.hpp. */
        @VerificationTrace {
            requirementId = "VICTORIOS-FW-001-01";
            parentRequirementId = "VICTORIOS-FW-001";
            subsystem = "Network";
            status = "verified";
            targetPhase = "Phase 6";
            component = "include/victorios/net/NicShmRing.hpp";
            smtProof = "";
            bmcProof = "verification/bmc/nic_shm_ring_bmc.cpp";
            tlaModel = "";
            runtimeTest = "tests/host/NicShmRingTest.cpp";
        }
        objective {
            verify requirement req : NicShmRingHeaderReq;
        }
    }

    verification def TraceFw00102 {
        doc /* Traces leaf requirement VICTORIOS-FW-001-02 to userspace/nicdrv/NicDrvMain.cpp. */
        @VerificationTrace {
            requirementId = "VICTORIOS-FW-001-02";
            parentRequirementId = "VICTORIOS-FW-001";
            subsystem = "Network";
            status = "runtime";
            targetPhase = "Phase 6";
            component = "userspace/nicdrv/NicDrvMain.cpp";
            smtProof = "";
            bmcProof = "";
            tlaModel = "";
            runtimeTest = "tests/qemu/test_net_firewall.py";
        }
        objective {
            verify requirement req : NicDriverServerReq;
        }
    }

    verification def TraceFw002 {
        doc /* Traces requirement VICTORIOS-FW-002 to NetFilter.hpp and NetSocketCapOps.cpp. */
        @VerificationTrace {
            requirementId = "VICTORIOS-FW-002";
            subsystem = "Network";
            status = "verified";
            targetPhase = "Phase 6";
            component = "include/victorios/net/NetFilter.hpp, userspace/net/NetSocketCapOps.cpp";
            smtProof = "verification/smt/pf_default_deny_proof.py";
            bmcProof = "verification/bmc/net_filter_bmc.cpp";
            tlaModel = "";
            runtimeTest = "tests/host/NetFilterTest.cpp";
        }
        objective {
            verify requirement req : StatefulPacketFilter;
        }
    }

    verification def TraceFw00201 {
        doc /* Traces leaf requirement VICTORIOS-FW-002-01 to NetFilter.hpp. */
        @VerificationTrace {
            requirementId = "VICTORIOS-FW-002-01";
            parentRequirementId = "VICTORIOS-FW-002";
            subsystem = "Network";
            status = "verified";
            targetPhase = "Phase 6";
            component = "include/victorios/net/NetFilter.hpp";
            smtProof = "verification/smt/pf_default_deny_proof.py";
            bmcProof = "verification/bmc/net_filter_bmc.cpp";
            tlaModel = "";
            runtimeTest = "tests/host/NetFilterTest.cpp";
        }
        objective {
            verify requirement req : NetFilterHeaderReq;
        }
    }

    verification def TraceFw00202 {
        doc /* Traces leaf requirement VICTORIOS-FW-002-02 to userspace/net/NetSocketCapOps.cpp. */
        @VerificationTrace {
            requirementId = "VICTORIOS-FW-002-02";
            parentRequirementId = "VICTORIOS-FW-002";
            subsystem = "Network";
            status = "runtime";
            targetPhase = "Phase 6";
            component = "userspace/net/NetSocketCapOps.cpp";
            smtProof = "";
            bmcProof = "";
            tlaModel = "";
            runtimeTest = "tests/qemu/test_net_firewall.py";
        }
        objective {
            verify requirement req : NetSocketCapOpsReq;
        }
    }

    verification def TraceFw00203 {
        doc /* Traces leaf requirement VICTORIOS-FW-002-03 to NetFilter.hpp. */
        @VerificationTrace {
            requirementId = "VICTORIOS-FW-002-03";
            parentRequirementId = "VICTORIOS-FW-002";
            subsystem = "Network";
            status = "verified";
            targetPhase = "Phase 6";
            component = "include/victorios/net/NetFilter.hpp";
            smtProof = "verification/smt/pf_default_deny_proof.py";
            bmcProof = "verification/bmc/net_filter_bmc.cpp";
            tlaModel = "";
            runtimeTest = "tests/host/NetFilterTest.cpp";
        }
        objective {
            verify requirement req : NetFilterFlowExpiryReq;
        }
    }

    verification def TraceNet002 {
        doc /* Traces requirement VICTORIOS-NET-002 to NetSynCookie.hpp, NetTcpEngine.hpp, and NetIpUdp.hpp. */
        @VerificationTrace {
            requirementId = "VICTORIOS-NET-002";
            subsystem = "Network";
            status = "verified";
            targetPhase = "Phase 6";
            component = "include/victorios/net/NetSynCookie.hpp, include/victorios/net/NetTcpEngine.hpp, include/victorios/net/NetIpUdp.hpp";
            smtProof = "";
            bmcProof = "verification/bmc/net_syn_cookie_bmc.cpp";
            tlaModel = "verification/tla/TcpSynCookie.tla";
            runtimeTest = "tests/host/NetSynCookieTest.cpp";
        }
        objective {
            verify requirement req : HostileWanTransportHardening;
        }
    }

    verification def TraceNet00201 {
        doc /* Traces leaf requirement VICTORIOS-NET-002-01 to NetSynCookie.hpp. */
        @VerificationTrace {
            requirementId = "VICTORIOS-NET-002-01";
            parentRequirementId = "VICTORIOS-NET-002";
            subsystem = "Network";
            status = "verified";
            targetPhase = "Phase 6";
            component = "include/victorios/net/NetSynCookie.hpp";
            smtProof = "";
            bmcProof = "verification/bmc/net_syn_cookie_bmc.cpp";
            tlaModel = "verification/tla/TcpSynCookie.tla";
            runtimeTest = "tests/host/NetSynCookieTest.cpp";
        }
        objective {
            verify requirement req : NetSynCookieHeaderReq;
        }
    }

    verification def TraceNet00202 {
        doc /* Traces leaf requirement VICTORIOS-NET-002-02 to NetTcpEngine.hpp. */
        @VerificationTrace {
            requirementId = "VICTORIOS-NET-002-02";
            parentRequirementId = "VICTORIOS-NET-002";
            subsystem = "Network";
            status = "verified";
            targetPhase = "Phase 6";
            component = "include/victorios/net/NetTcpEngine.hpp";
            smtProof = "";
            bmcProof = "";
            tlaModel = "verification/tla/TcpSynCookie.tla";
            runtimeTest = "tests/host/NetStackTest.cpp";
        }
        objective {
            verify requirement req : NetTcpEngineHardeningReq;
        }
    }

    verification def TraceNet00203 {
        doc /* Traces leaf requirement VICTORIOS-NET-002-03 to NetIpUdp.hpp. */
        @VerificationTrace {
            requirementId = "VICTORIOS-NET-002-03";
            parentRequirementId = "VICTORIOS-NET-002";
            subsystem = "Network";
            status = "runtime";
            targetPhase = "Phase 6";
            component = "include/victorios/net/NetIpUdp.hpp";
            smtProof = "";
            bmcProof = "";
            tlaModel = "";
            runtimeTest = "tests/host/NetProtocolsTest.cpp";
        }
        objective {
            verify requirement req : NetIpUdpHardeningReq;
        }
    }
}
