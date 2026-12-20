package VictoriosCapabilityRequirements {
    doc /* Security and encoding requirements for kernel capability descriptors. */
    private import ScalarValues::*;
    private import VictoriosNormativeRef::*;

    part def CapabilityObject {
        doc /* Model representation of a kernel Capability descriptor. */
        attribute kind : Integer;
        attribute rightsMask : Integer;
        attribute objectId : Integer;
        attribute badge : Integer;
    }

    requirement def <'VICTORIOS-SEC-CAP-001'> CapabilityMonotonicAttenuation {
        @NormativeRef {
            'standard' = "VICTORIOS-SEC";
            volume = "Microkernel";
            clause = "VICTORIOS-SEC-CAP-001";
            normType = "shall";
        }
        doc /*
         * CapabilityRights::attenuate and Capability::mint shall never grant
         * permission bits outside the source capability rights or kRightAll.
         */
        subject cap : CapabilityObject;
    }

    requirement def <'VICTORIOS-SEC-CAP-002'> CapabilityBadgeImmutability {
        @NormativeRef {
            'standard' = "VICTORIOS-SEC";
            volume = "Microkernel";
            clause = "VICTORIOS-SEC-CAP-002";
            normType = "shall";
        }
        doc /*
         * Capability::mint shall preserve any non-zero badge, apply newBadge
         * only when badge is zero, preserve kind and objectId, and return a
         * Null invalid capability when called on an invalid capability.
         */
        subject cap : CapabilityObject;
    }

    requirement def <'VICTORIOS-SEC-CAP-003'> CapabilityResourceEncoding {
        @NormativeRef {
            'standard' = "VICTORIOS-SEC";
            volume = "Microkernel";
            clause = "VICTORIOS-SEC-CAP-003";
            normType = "shall";
        }
        doc /*
         * encodeIoPortRange and ioPortRangeContains shall enforce half-open
         * range checks with empty match when count is zero. encodeIrqGsi and
         * decodeIrqGsi shall provide lossless round-trip encoding with zero
         * decoding to 0xFFFFFFFF.
         */
        subject cap : CapabilityObject;
    }
}
