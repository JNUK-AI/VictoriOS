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
        doc /* Capability attenuation and minting shall never grant permission bits outside the source rights. */
        subject cap : CapabilityObject;
    }

    requirement def <'VICTORIOS-SEC-CAP-002'> CapabilityBadgeImmutability {
        @NormativeRef {
            'standard' = "VICTORIOS-SEC";
            volume = "Microkernel";
            clause = "VICTORIOS-SEC-CAP-002";
            normType = "shall";
        }
        doc /* Capability minting shall preserve non-zero badges and return an invalid capability for null inputs. */
        subject cap : CapabilityObject;
    }

    requirement def <'VICTORIOS-SEC-CAP-003'> CapabilityResourceEncoding {
        @NormativeRef {
            'standard' = "VICTORIOS-SEC";
            volume = "Microkernel";
            clause = "VICTORIOS-SEC-CAP-003";
            normType = "shall";
        }
        doc /* Port-range and interrupt encoders shall enforce half-open bounds with lossless round trips. */
        subject cap : CapabilityObject;
    }
}
