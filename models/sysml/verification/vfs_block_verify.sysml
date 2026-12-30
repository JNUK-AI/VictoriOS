package VictoriosVfsBlockVerify {
    doc /* Verification cases tracing the extracted VFS IPC block device adapter. */
    private import VictoriosNormativeRef::*;
    private import VictoriosVfsBlockRequirements::*;

    verification def TraceSrvVfs002 {
        doc /* Traces requirement VICTORIOS-SRV-VFS-002 to the VFS IPC block device adapter header and source. */
        @VerificationTrace {
            requirementId = "VICTORIOS-SRV-VFS-002";
            subsystem = "Server";
            status = "audited_tcb";
            targetPhase = "Phase 3";
            component = "userspace/vfs/VfsIpcBlockDevice.hpp, userspace/vfs/VfsIpcBlockDevice.cpp";
            smtProof = "";
            bmcProof = "";
            tlaModel = "";
            runtimeTest = "tests/qemu/test_fault_injection.py";
        }
        objective {
            verify requirement req : VfsIpcBlockDeviceAdapter;
        }
    }

    verification def TraceSrvVfs00201 {
        doc /* Traces leaf requirement VICTORIOS-SRV-VFS-002-01 to userspace/vfs/VfsIpcBlockDevice.hpp. */
        @VerificationTrace {
            requirementId = "VICTORIOS-SRV-VFS-002-01";
            parentRequirementId = "VICTORIOS-SRV-VFS-002";
            subsystem = "Server";
            status = "audited_tcb";
            targetPhase = "Phase 3";
            component = "userspace/vfs/VfsIpcBlockDevice.hpp";
            smtProof = "";
            bmcProof = "";
            tlaModel = "";
            runtimeTest = "tests/qemu/test_fault_injection.py";
        }
        objective {
            verify requirement req : VfsIpcBlockDeviceAdapterLeaf01;
        }
    }

    verification def TraceSrvVfs00202 {
        doc /* Traces leaf requirement VICTORIOS-SRV-VFS-002-02 to userspace/vfs/VfsIpcBlockDevice.cpp. */
        @VerificationTrace {
            requirementId = "VICTORIOS-SRV-VFS-002-02";
            parentRequirementId = "VICTORIOS-SRV-VFS-002";
            subsystem = "Server";
            status = "audited_tcb";
            targetPhase = "Phase 3";
            component = "userspace/vfs/VfsIpcBlockDevice.cpp";
            smtProof = "";
            bmcProof = "";
            tlaModel = "";
            runtimeTest = "tests/qemu/test_fault_injection.py";
        }
        objective {
            verify requirement req : VfsIpcBlockDeviceAdapterLeaf02;
        }
    }
}
