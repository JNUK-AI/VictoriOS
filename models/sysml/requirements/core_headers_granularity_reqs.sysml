package VictoriosCoreHeadersGranularityRequirements {
    doc /* Granular leaf requirements covering core header C++ symbols for strict traceability closure. */
    private import VictoriosNormativeRef::*;

    requirement def <'VICTORIOS-SRV-VFS-001-22'> Ext2TypesSrvVfs001Leaf22 {
        @NormativeRef {
            'standard' = "VICTORIOS-SEC";
            volume = "Core Headers";
            clause = "VICTORIOS-SRV-VFS-001-22";
            normType = "shall";
        }
        doc /* The Ext2Types header shall provide core interface declarations for group 22. */
    }

    requirement def <'VICTORIOS-CORE-004-10'> MountProviderOpsCore004Leaf10 {
        @NormativeRef {
            'standard' = "VICTORIOS-SEC";
            volume = "Core Headers";
            clause = "VICTORIOS-CORE-004-10";
            normType = "shall";
        }
        doc /* The MountProviderOps header shall provide core interface declarations for group 10. */
    }

    requirement def <'VICTORIOS-SRV-DRV-001-06'> CmosRtcSrvDrv001Leaf06 {
        @NormativeRef {
            'standard' = "VICTORIOS-SEC";
            volume = "Core Headers";
            clause = "VICTORIOS-SRV-DRV-001-06";
            normType = "shall";
        }
        doc /* The CmosRtc header shall provide core interface declarations for group 06. */
    }

    requirement def <'VICTORIOS-IPC-002-01'> SyscallOpsIpc002Leaf01 {
        @NormativeRef {
            'standard' = "VICTORIOS-SEC";
            volume = "Core Headers";
            clause = "VICTORIOS-IPC-002-01";
            normType = "shall";
        }
        doc /* The SyscallOps header shall provide core interface declarations for group 01. */
    }

    requirement def <'VICTORIOS-IPC-002-02'> SyscallOpsIpc002Leaf02 {
        @NormativeRef {
            'standard' = "VICTORIOS-SEC";
            volume = "Core Headers";
            clause = "VICTORIOS-IPC-002-02";
            normType = "shall";
        }
        doc /* The SyscallOps header shall provide core interface declarations for group 02. */
    }

    requirement def <'VICTORIOS-IPC-002-03'> SyscallOpsIpc002Leaf03 {
        @NormativeRef {
            'standard' = "VICTORIOS-SEC";
            volume = "Core Headers";
            clause = "VICTORIOS-IPC-002-03";
            normType = "shall";
        }
        doc /* The SyscallOps header shall bound fast-IPC badges to 32 bits and provide saturating tick addition. */
    }

    requirement def <'VICTORIOS-SEC-IOMMU-001-01'> IommuDmarAndDomainTableLeaf01 {
        @NormativeRef {
            'standard' = "Intel VT-d";
            volume = "Architecture Spec";
            clause = "Sec. 3.4 / 8.3 / 8.4";
            normType = "shall";
        }
        doc /* The DMAR parser and VT-d domain table shall validate scope bounds, flush non-coherent caches, and roll back partial mappings. */
    }

    requirement def <'VICTORIOS-SEC-IOMMU-001-02'> IommuVtdHardwareControllerLeaf02 {
        @NormativeRef {
            'standard' = "Intel VT-d";
            volume = "Architecture Spec";
            clause = "Sec. 5.1 / 10.4";
            normType = "shall";
        }
        doc /* The VT-d hardware controller shall probe 16 kB MMIO windows, intersect DRHD capabilities, and enable Interrupt Remapping cleanly. */
    }

    requirement def <'VICTORIOS-SEC-IOMMU-001-03'> IommuVtdHardwareControllerLeaf03 {
        @NormativeRef {
            'standard' = "Intel VT-d";
            volume = "Architecture Spec";
            clause = "Sec. 5.1 / 10.4";
            normType = "shall";
        }
        doc /* The VT-d descriptor and controller types shall probe 16 kB windows, intersect DRHD capabilities, and enable Interrupt Remapping. */
    }

    requirement def <'VICTORIOS-SEC-IOMMU-001-04'> IommuVtdPlatformBringupLeaf04 {
        @NormativeRef {
            'standard' = "Intel VT-d";
            volume = "Architecture Spec";
            clause = "Sec. 5.1 / 10.4";
            normType = "shall";
        }
        doc /* The kernel VT-d platform unit shall defer BusMaster, map DRHD windows, and fail closed when translation fails. */
    }

    requirement def <'VICTORIOS-SEC-IOMMU-001-05'> IommuVtdPlatformDeclLeaf05 {
        @NormativeRef {
            'standard' = "Intel VT-d";
            volume = "Architecture Spec";
            clause = "Sec. 5.1 / 10.4";
            normType = "shall";
        }
        doc /* The kernel VT-d platform header shall declare deferred BusMaster, DRHD probing, and enablement interfaces. */
    }

    requirement def <'POSIX-2024-C17-002-06'> FloatParseOpsPc17002Leaf06 {
        @NormativeRef {
            'standard' = "IEEE Std 1003.1-2024";
            volume = "XSH";
            clause = "POSIX-2024-C17-002-06";
            normType = "shall";
        }
        doc /* The FloatParseOps header shall provide core interface declarations for group 06. */
    }

    requirement def <'POSIX-2024-C17-002-07'> FloatParseOpsPc17002Leaf07 {
        @NormativeRef {
            'standard' = "IEEE Std 1003.1-2024";
            volume = "XSH";
            clause = "POSIX-2024-C17-002-07";
            normType = "shall";
        }
        doc /* The FloatParseOps header shall provide core interface declarations for group 07. */
    }

    requirement def <'POSIX-2024-C17-002-08'> FloatParseOpsPc17002Leaf08 {
        @NormativeRef {
            'standard' = "IEEE Std 1003.1-2024";
            volume = "XSH";
            clause = "POSIX-2024-C17-002-08";
            normType = "shall";
        }
        doc /* The FloatParseOps header shall provide core interface declarations for group 08. */
    }

    requirement def <'POSIX-2024-STR-001-27'> FormatSpecPstr001Leaf27 {
        @NormativeRef {
            'standard' = "IEEE Std 1003.1-2024";
            volume = "XSH";
            clause = "POSIX-2024-STR-001-27";
            normType = "shall";
        }
        doc /* The FormatSpec header shall provide core interface declarations for group 27. */
    }

    requirement def <'POSIX-2024-STR-001-28'> FormatSpecPstr001Leaf28 {
        @NormativeRef {
            'standard' = "IEEE Std 1003.1-2024";
            volume = "XSH";
            clause = "POSIX-2024-STR-001-28";
            normType = "shall";
        }
        doc /* The FormatSpec header shall provide core interface declarations for group 28. */
    }

    requirement def <'POSIX-2024-STR-001-29'> IconvOpsPstr001Leaf29 {
        @NormativeRef {
            'standard' = "IEEE Std 1003.1-2024";
            volume = "XSH";
            clause = "POSIX-2024-STR-001-29";
            normType = "shall";
        }
        doc /* The IconvOps header shall provide core interface declarations for group 29. */
    }

    requirement def <'POSIX-2024-STR-001-30'> LocaleOpsPstr001Leaf30 {
        @NormativeRef {
            'standard' = "IEEE Std 1003.1-2024";
            volume = "XSH";
            clause = "POSIX-2024-STR-001-30";
            normType = "shall";
        }
        doc /* The LocaleOps header shall provide core interface declarations for group 30. */
    }

    requirement def <'POSIX-2024-STR-001-31'> LocaleOpsPstr001Leaf31 {
        @NormativeRef {
            'standard' = "IEEE Std 1003.1-2024";
            volume = "XSH";
            clause = "POSIX-2024-STR-001-31";
            normType = "shall";
        }
        doc /* The LocaleOps header shall provide core interface declarations for group 31. */
    }

    requirement def <'POSIX-2024-STR-001-32'> LocaleOpsPstr001Leaf32 {
        @NormativeRef {
            'standard' = "IEEE Std 1003.1-2024";
            volume = "XSH";
            clause = "POSIX-2024-STR-001-32";
            normType = "shall";
        }
        doc /* The LocaleOps header shall provide core interface declarations for group 32. */
    }

    requirement def <'POSIX-2024-C17-001-122'> MathOpsPc17001Leaf122 {
        @NormativeRef {
            'standard' = "IEEE Std 1003.1-2024";
            volume = "XSH";
            clause = "POSIX-2024-C17-001-122";
            normType = "shall";
        }
        doc /* The MathOps header shall provide core interface declarations for group 122. */
    }

    requirement def <'POSIX-2024-C17-001-123'> MathOpsPc17001Leaf123 {
        @NormativeRef {
            'standard' = "IEEE Std 1003.1-2024";
            volume = "XSH";
            clause = "POSIX-2024-C17-001-123";
            normType = "shall";
        }
        doc /* The MathOps header shall provide core interface declarations for group 123. */
    }

    requirement def <'POSIX-2024-C17-001-124'> MathOpsPc17001Leaf124 {
        @NormativeRef {
            'standard' = "IEEE Std 1003.1-2024";
            volume = "XSH";
            clause = "POSIX-2024-C17-001-124";
            normType = "shall";
        }
        doc /* The MathOps header shall provide core interface declarations for group 124. */
    }

    requirement def <'POSIX-2024-STR-001-33'> PathNormOpsPstr001Leaf33 {
        @NormativeRef {
            'standard' = "IEEE Std 1003.1-2024";
            volume = "XSH";
            clause = "POSIX-2024-STR-001-33";
            normType = "shall";
        }
        doc /* The PathNormOps header shall provide core interface declarations for group 33. */
    }

    requirement def <'POSIX-2024-STR-001-34'> PathNormOpsPstr001Leaf34 {
        @NormativeRef {
            'standard' = "IEEE Std 1003.1-2024";
            volume = "XSH";
            clause = "POSIX-2024-STR-001-34";
            normType = "shall";
        }
        doc /* The PathNormOps header shall provide core interface declarations for group 34. */
    }

    requirement def <'POSIX-2024-STR-001-35'> PathNormOpsPstr001Leaf35 {
        @NormativeRef {
            'standard' = "IEEE Std 1003.1-2024";
            volume = "XSH";
            clause = "POSIX-2024-STR-001-35";
            normType = "shall";
        }
        doc /* The PathNormOps header shall provide core interface declarations for group 35. */
    }

    requirement def <'POSIX-2024-STR-001-36'> PatternOpsPstr001Leaf36 {
        @NormativeRef {
            'standard' = "IEEE Std 1003.1-2024";
            volume = "XSH";
            clause = "POSIX-2024-STR-001-36";
            normType = "shall";
        }
        doc /* The PatternOps header shall provide core interface declarations for group 36. */
    }

    requirement def <'POSIX-2024-C17-001-125'> PrintfScanfPc17001Leaf125 {
        @NormativeRef {
            'standard' = "IEEE Std 1003.1-2024";
            volume = "XSH";
            clause = "POSIX-2024-C17-001-125";
            normType = "shall";
        }
        doc /* The PrintfScanf header shall provide core interface declarations for group 125. */
    }

    requirement def <'POSIX-2024-STR-001-37'> RegexCompilePstr001Leaf37 {
        @NormativeRef {
            'standard' = "IEEE Std 1003.1-2024";
            volume = "XSH";
            clause = "POSIX-2024-STR-001-37";
            normType = "shall";
        }
        doc /* The RegexCompile header shall provide core interface declarations for group 37. */
    }

    requirement def <'POSIX-2024-STR-001-38'> RegexExecPstr001Leaf38 {
        @NormativeRef {
            'standard' = "IEEE Std 1003.1-2024";
            volume = "XSH";
            clause = "POSIX-2024-STR-001-38";
            normType = "shall";
        }
        doc /* The RegexExec header shall provide core interface declarations for group 38. */
    }

    requirement def <'POSIX-2024-STR-001-39'> RegexExecPstr001Leaf39 {
        @NormativeRef {
            'standard' = "IEEE Std 1003.1-2024";
            volume = "XSH";
            clause = "POSIX-2024-STR-001-39";
            normType = "shall";
        }
        doc /* The RegexExec header shall provide core interface declarations for group 39. */
    }

    requirement def <'POSIX-2024-STR-001-40'> SearchOpsPstr001Leaf40 {
        @NormativeRef {
            'standard' = "IEEE Std 1003.1-2024";
            volume = "XSH";
            clause = "POSIX-2024-STR-001-40";
            normType = "shall";
        }
        doc /* The SearchOps header shall provide core interface declarations for group 40. */
    }

    requirement def <'POSIX-2024-C17-002-09'> SortSearchOpsPc17002Leaf09 {
        @NormativeRef {
            'standard' = "IEEE Std 1003.1-2024";
            volume = "XSH";
            clause = "POSIX-2024-C17-002-09";
            normType = "shall";
        }
        doc /* The SortSearchOps header shall provide core interface declarations for group 09. */
    }

    requirement def <'POSIX-2024-FS-001-12'> SpawnOpsPfs001Leaf12 {
        @NormativeRef {
            'standard' = "IEEE Std 1003.1-2024";
            volume = "XSH";
            clause = "POSIX-2024-FS-001-12";
            normType = "shall";
        }
        doc /* The SpawnOps header shall provide core interface declarations for group 12. */
    }

    requirement def <'POSIX-2024-STR-001-41'> StringOpsPstr001Leaf41 {
        @NormativeRef {
            'standard' = "IEEE Std 1003.1-2024";
            volume = "XSH";
            clause = "POSIX-2024-STR-001-41";
            normType = "shall";
        }
        doc /* The StringOps header shall provide core interface declarations for group 41. */
    }

    requirement def <'POSIX-2024-STR-001-42'> StringOpsPstr001Leaf42 {
        @NormativeRef {
            'standard' = "IEEE Std 1003.1-2024";
            volume = "XSH";
            clause = "POSIX-2024-STR-001-42";
            normType = "shall";
        }
        doc /* The StringOps header shall provide core interface declarations for group 42. */
    }

    requirement def <'POSIX-2024-STR-001-43'> StringOpsPstr001Leaf43 {
        @NormativeRef {
            'standard' = "IEEE Std 1003.1-2024";
            volume = "XSH";
            clause = "POSIX-2024-STR-001-43";
            normType = "shall";
        }
        doc /* The StringOps header shall provide core interface declarations for group 43. */
    }

    requirement def <'POSIX-2024-STR-001-44'> StringOpsPstr001Leaf44 {
        @NormativeRef {
            'standard' = "IEEE Std 1003.1-2024";
            volume = "XSH";
            clause = "POSIX-2024-STR-001-44";
            normType = "shall";
        }
        doc /* The StringOps header shall provide core interface declarations for group 44. */
    }

    requirement def <'POSIX-2024-STR-001-45'> StringTokenErrPstr001Leaf45 {
        @NormativeRef {
            'standard' = "IEEE Std 1003.1-2024";
            volume = "XSH";
            clause = "POSIX-2024-STR-001-45";
            normType = "shall";
        }
        doc /* The StringTokenErr header shall provide core interface declarations for group 45. */
    }

    requirement def <'POSIX-2024-STR-001-46'> StringTokenErrPstr001Leaf46 {
        @NormativeRef {
            'standard' = "IEEE Std 1003.1-2024";
            volume = "XSH";
            clause = "POSIX-2024-STR-001-46";
            normType = "shall";
        }
        doc /* The StringTokenErr header shall provide core interface declarations for group 46. */
    }

    requirement def <'POSIX-2024-STR-001-47'> TimeAndPathPstr001Leaf47 {
        @NormativeRef {
            'standard' = "IEEE Std 1003.1-2024";
            volume = "XSH";
            clause = "POSIX-2024-STR-001-47";
            normType = "shall";
        }
        doc /* The TimeAndPath header shall provide core interface declarations for group 47. */
    }

    requirement def <'POSIX-2024-STR-001-48'> TimeAndPathPstr001Leaf48 {
        @NormativeRef {
            'standard' = "IEEE Std 1003.1-2024";
            volume = "XSH";
            clause = "POSIX-2024-STR-001-48";
            normType = "shall";
        }
        doc /* The TimeAndPath header shall provide core interface declarations for group 48. */
    }

    requirement def <'VICTORIOS-SRV-NET-001-15'> NetProtocolsSrvNet001Leaf15 {
        @NormativeRef {
            'standard' = "VICTORIOS-SEC";
            volume = "Core Headers";
            clause = "VICTORIOS-SRV-NET-001-15";
            normType = "shall";
        }
        doc /* The NetProtocols header shall provide core interface declarations for group 15. */
    }

    requirement def <'VICTORIOS-SRV-NET-001-16'> NetWireTypesSrvNet001Leaf16 {
        @NormativeRef {
            'standard' = "VICTORIOS-SEC";
            volume = "Core Headers";
            clause = "VICTORIOS-SRV-NET-001-16";
            normType = "shall";
        }
        doc /* The NetWireTypes header shall provide core interface declarations for group 16. */
    }

    requirement def <'VICTORIOS-SRV-NET-001-17'> NetWireTypesSrvNet001Leaf17 {
        @NormativeRef {
            'standard' = "VICTORIOS-SEC";
            volume = "Core Headers";
            clause = "VICTORIOS-SRV-NET-001-17";
            normType = "shall";
        }
        doc /* The NetWireTypes header shall provide core interface declarations for group 17. */
    }

    requirement def <'VICTORIOS-CORE-002-09'> ScmRightsOpsCore002Leaf09 {
        @NormativeRef {
            'standard' = "VICTORIOS-SEC";
            volume = "Core Headers";
            clause = "VICTORIOS-CORE-002-09";
            normType = "shall";
        }
        doc /* The ScmRightsOps header shall provide core interface declarations for group 09. */
    }

    requirement def <'VICTORIOS-SRV-POSIX-001-57'> CredentialsSrvPosix001Leaf57 {
        @NormativeRef {
            'standard' = "VICTORIOS-SEC";
            volume = "Core Headers";
            clause = "VICTORIOS-SRV-POSIX-001-57";
            normType = "shall";
        }
        doc /* The Credentials header shall provide core interface declarations for group 57. */
    }

    requirement def <'VICTORIOS-SIG-001-01'> SignalSyscallOpsSig001Leaf01 {
        @NormativeRef {
            'standard' = "VICTORIOS-SEC";
            volume = "Core Headers";
            clause = "VICTORIOS-SIG-001-01";
            normType = "shall";
        }
        doc /* The SignalSyscallOps header shall provide core interface declarations for group 01. */
    }

    requirement def <'VICTORIOS-SIG-001-02'> SignalSyscallOpsSig001Leaf02 {
        @NormativeRef {
            'standard' = "VICTORIOS-SEC";
            volume = "Core Headers";
            clause = "VICTORIOS-SIG-001-02";
            normType = "shall";
        }
        doc /* The SignalSyscallOps header shall provide core interface declarations for group 02. */
    }

    requirement def <'VICTORIOS-SEC-MEM-003-04'> OwnershipSecMem003Leaf04 {
        @NormativeRef {
            'standard' = "VICTORIOS-SEC";
            volume = "Core Headers";
            clause = "VICTORIOS-SEC-MEM-003-04";
            normType = "shall";
        }
        doc /* The Ownership header shall provide core interface declarations for group 04. */
    }

    requirement def <'POSIX-2024-XCU-SH-08'> ShellArithExpandPxcuShLeaf08 {
        @NormativeRef {
            'standard' = "IEEE Std 1003.1-2024";
            volume = "XSH";
            clause = "POSIX-2024-XCU-SH-08";
            normType = "shall";
        }
        doc /* The ShellArithExpand header shall provide core interface declarations for group 08. */
    }

    requirement def <'POSIX-2024-XCU-SH-09'> ShellArithExpandPxcuShLeaf09 {
        @NormativeRef {
            'standard' = "IEEE Std 1003.1-2024";
            volume = "XSH";
            clause = "POSIX-2024-XCU-SH-09";
            normType = "shall";
        }
        doc /* The ShellArithExpand header shall provide core interface declarations for group 09. */
    }

    requirement def <'POSIX-2024-XCU-SH-10'> ShellArithExpandPxcuShLeaf10 {
        @NormativeRef {
            'standard' = "IEEE Std 1003.1-2024";
            volume = "XSH";
            clause = "POSIX-2024-XCU-SH-10";
            normType = "shall";
        }
        doc /* The ShellArithExpand header shall provide core interface declarations for group 10. */
    }

    requirement def <'POSIX-2024-XCU-SH-11'> ShellCorePxcuShLeaf11 {
        @NormativeRef {
            'standard' = "IEEE Std 1003.1-2024";
            volume = "XSH";
            clause = "POSIX-2024-XCU-SH-11";
            normType = "shall";
        }
        doc /* The ShellCore header shall provide core interface declarations for group 11. */
    }

    requirement def <'VICTORIOS-CORE-003-10'> InputEventCore003Leaf10 {
        @NormativeRef {
            'standard' = "VICTORIOS-SEC";
            volume = "Core Headers";
            clause = "VICTORIOS-CORE-003-10";
            normType = "shall";
        }
        doc /* The InputEvent header shall provide core interface declarations for group 10. */
    }

    requirement def <'VICTORIOS-CORE-003-11'> Ps2MouseCore003Leaf11 {
        @NormativeRef {
            'standard' = "VICTORIOS-SEC";
            volume = "Core Headers";
            clause = "VICTORIOS-CORE-003-11";
            normType = "shall";
        }
        doc /* The Ps2Mouse header shall provide core interface declarations for group 11. */
    }

    requirement def <'VICTORIOS-SEC-DISP-001-03'> DispatchGuardsSecDisp001Leaf03 {
        @NormativeRef {
            'standard' = "VICTORIOS-SEC";
            volume = "Core Headers";
            clause = "VICTORIOS-SEC-DISP-001-03";
            normType = "shall";
        }
        doc /* The DispatchGuards header shall provide core interface declarations for group 03. */
    }

    requirement def <'VICTORIOS-ELF-002-01'> ExecOpsElf002Leaf01 {
        @NormativeRef {
            'standard' = "VICTORIOS-SEC";
            volume = "Core Headers";
            clause = "VICTORIOS-ELF-002-01";
            normType = "shall";
        }
        doc /* The ExecOps header shall provide core interface declarations for group 01. */
    }

    requirement def <'VICTORIOS-ELF-002-02'> ExecOpsElf002Leaf02 {
        @NormativeRef {
            'standard' = "VICTORIOS-SEC";
            volume = "Core Headers";
            clause = "VICTORIOS-ELF-002-02";
            normType = "shall";
        }
        doc /* The ExecOps header shall provide core interface declarations for group 02. */
    }

    requirement def <'VICTORIOS-HAL-PCIE-001'> PcieEcamAndMsiFramework {
        @NormativeRef {
            'standard' = "PCI Express Base Specification";
            volume = "Rev. 5.0";
            clause = "Sec. 7.2 / 7.7";
            normType = "shall";
        }
        doc /* The PCIe framework shall parse MCFG segments, walk capabilities, and encode MSI descriptors safely. */
    }

    requirement def <'VICTORIOS-HAL-PCIE-001-01'> PcieEcamAndMsiFrameworkLeaf01 {
        @NormativeRef {
            'standard' = "PCI Express Base Specification";
            volume = "Rev. 5.0";
            clause = "Sec. 7.2 / 7.7";
            normType = "shall";
        }
        doc /* The AcpiMcfgParser type shall decode bounded MCFG segment allocations and reject malformed table lengths. */
    }

    requirement def <'VICTORIOS-HAL-PCIE-001-02'> PcieEcamAndMsiFrameworkLeaf02 {
        @NormativeRef {
            'standard' = "PCI Express Base Specification";
            volume = "Rev. 5.0";
            clause = "Sec. 7.2 / 7.7";
            normType = "shall";
        }
        doc /* The PcieEcamSpace type shall compute bounded ECAM offsets and walk capability lists without cycles. */
    }

    requirement def <'VICTORIOS-HAL-PCIE-001-03'> PcieEcamAndMsiFrameworkLeaf03 {
        @NormativeRef {
            'standard' = "PCI Express Base Specification";
            volume = "Rev. 5.0";
            clause = "Sec. 7.2 / 7.7";
            normType = "shall";
        }
        doc /* The PcieMsiEncoder type shall encode LAPIC MSI messages and mask MSI-X entries before programming. */
    }

    requirement def <'VICTORIOS-HAL-PCIE-001-04'> PcieEcamAndMsiFrameworkLeaf04 {
        @NormativeRef {
            'standard' = "PCI Express Base Specification";
            volume = "Rev. 5.0";
            clause = "Sec. 7.6 / 7.8.4";
            normType = "shall";
        }
        doc /* The PCIe framework shall traverse extended capabilities safely and snapshot or clear AER registers. */
    }

    requirement def <'VICTORIOS-HAL-PCIE-001-05'> PcieEcamAndMsiFrameworkLeaf05 {
        @NormativeRef {
            'standard' = "PCI Local Bus Specification";
            volume = "Rev. 3.0";
            clause = "Sec. 6.8";
            normType = "shall";
        }
        doc /* The PcieMsiEncoder type shall locate standard PCI MSI capabilities and programme 32-bit or 64-bit vectors safely. */
    }

    requirement def <'VICTORIOS-HAL-PCIE-001-06'> PcieEcamAndMsiFrameworkLeaf06 {
        @NormativeRef {
            'standard' = "USB Device Class Definition for HID";
            volume = "Rev. 1.11";
            clause = "Appendix B";
            normType = "shall";
        }
        doc /* The UsbHidBoot header shall build bounded control setup packets and parse boot-protocol HID descriptors. */
    }

    requirement def <'VICTORIOS-HAL-PCIE-001-07'> PcieEcamAndMsiFrameworkLeaf07 {
        @NormativeRef {
            'standard' = "USB Device Class Definition for HID";
            volume = "Rev. 1.11";
            clause = "Appendix B";
            normType = "shall";
        }
        doc /* The UsbHidBoot header shall decode boot-protocol keyboard and mouse reports into InputEvent records. */
    }

    requirement def <'VICTORIOS-HAL-PCIE-001-08'> PcieEcamAndMsiFrameworkLeaf08 {
        @NormativeRef {
            'standard' = "USB Device Class Definition for HID";
            volume = "Rev. 1.11";
            clause = "Appendix B";
            normType = "shall";
        }
        doc /* The UsbHidBoot header shall parse configuration descriptors and extract boot-protocol HID endpoints. */
    }

    requirement def <'VICTORIOS-ARCH-MCA-001'> MachineCheckArchitectureDecoder {
        @NormativeRef {
            'standard' = "Intel SDM";
            volume = "Vol. 3B";
            clause = "Sec. 16.3 / 16.9";
            normType = "shall";
        }
        doc /* The MachineCheck module shall decode x86_64 MCA banks safely and bound bank scans to 32 entries. */
    }

    requirement def <'VICTORIOS-ARCH-MCA-001-01'> MachineCheckArchitectureDecoderLeaf01 {
        @NormativeRef {
            'standard' = "Intel SDM";
            volume = "Vol. 3B";
            clause = "Sec. 16.3.1 / 16.3.2";
            normType = "shall";
        }
        doc /* The MachineCheck header shall define canonical MSR indices and MCi_STATUS flag masks. */
    }

    requirement def <'VICTORIOS-ARCH-MCA-001-02'> MachineCheckArchitectureDecoderLeaf02 {
        @NormativeRef {
            'standard' = "Intel SDM";
            volume = "Vol. 3B";
            clause = "Sec. 16.9";
            normType = "shall";
        }
        doc /* The MachineCheck decoder shall classify compound MCA error codes and extract fault metadata. */
    }

    requirement def <'VICTORIOS-ARCH-MCA-001-03'> MachineCheckArchitectureDecoderLeaf03 {
        @NormativeRef {
            'standard' = "Intel SDM";
            volume = "Vol. 3B";
            clause = "Sec. 16.3 / 16.10";
            normType = "shall";
        }
        doc /* The MachineCheck scanner shall bound MSR bank iteration and isolate raw rdmsr reads. */
    }

}
