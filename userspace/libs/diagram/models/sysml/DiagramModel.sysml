package DiagramBlocks {
    doc /* Portable geometry and graph queries. */
    part def PortableDiagram {
        doc /* A directed graph with stable layout and rectangle queries. */
    }
}

package DiagramRequirements {
    doc /* Geometry, reachability and layout obligations. */
    private import VictoriosNormativeRef::*;

    requirement def <'VICTORIOS-DIAGRAM-001'> DiagramBounds {
        doc /* The query shall include the left and top edges of a nonempty half-open rectangle. */
        @NormativeRef {
            'standard' = "JNUK-AI delivery plan";
            volume = "Phase 3";
            clause = "VO-03";
            normType = "shall";
        }
    }

    requirement def <'VICTORIOS-DIAGRAM-002'> DiagramPick {
        doc /* The query shall return the last visible hit or zero for a miss. */
        @NormativeRef {
            'standard' = "JNUK-AI delivery plan";
            volume = "Phase 3";
            clause = "VO-03";
            normType = "shall";
        }
    }

    requirement def <'VICTORIOS-DIAGRAM-003'> DiagramStorage {
        doc /* The graph shall retain isolated vertices by stable identifier. */
        @NormativeRef {
            'standard' = "JNUK-AI delivery plan";
            volume = "Phase 3";
            clause = "VO-04";
            normType = "shall";
        }
    }

    requirement def <'VICTORIOS-DIAGRAM-004'> DiagramEndpoints {
        doc /* The graph shall report unresolved endpoints before inserting an edge. */
        @NormativeRef {
            'standard' = "JNUK-AI delivery plan";
            volume = "Phase 3";
            clause = "VO-04";
            normType = "shall";
        }
    }

    requirement def <'VICTORIOS-DIAGRAM-005'> DiagramAdjacency {
        doc /* The graph shall index every accepted edge in both directions. */
        @NormativeRef {
            'standard' = "JNUK-AI delivery plan";
            volume = "Phase 3";
            clause = "VO-04";
            normType = "shall";
        }
    }

    requirement def <'VICTORIOS-DIAGRAM-006'> DiagramTraversal {
        doc /* The traversal shall visit each reachable identifier once in the requested direction. */
        @NormativeRef {
            'standard' = "JNUK-AI delivery plan";
            volume = "Phase 3";
            clause = "VO-04";
            normType = "shall";
        }
    }

    requirement def <'VICTORIOS-DIAGRAM-007'> DiagramTermination {
        doc /* The traversal shall stop after visiting each reachable vertex in a cycle once. */
        @NormativeRef {
            'standard' = "JNUK-AI delivery plan";
            volume = "Phase 3";
            clause = "VO-04";
            normType = "shall";
        }
    }

    requirement def <'VICTORIOS-DIAGRAM-008'> DiagramPosition {
        doc /* The layout shall assign a searchable position to each vertex. */
        @NormativeRef {
            'standard' = "JNUK-AI delivery plan";
            volume = "Phase 3";
            clause = "VO-05";
            normType = "shall";
        }
    }

    requirement def <'VICTORIOS-DIAGRAM-009'> DiagramLayers {
        doc /* The layout shall place a child after all its parents on acyclic paths. */
        @NormativeRef {
            'standard' = "JNUK-AI delivery plan";
            volume = "Phase 3";
            clause = "VO-05";
            normType = "shall";
        }
    }

    requirement def <'VICTORIOS-DIAGRAM-010'> DiagramOrder {
        doc /* The layout shall break cycles and layer ties by ascending stable identifier. */
        @NormativeRef {
            'standard' = "JNUK-AI delivery plan";
            volume = "Phase 3";
            clause = "VO-05";
            normType = "shall";
        }
    }
}

package DiagramVerification {
    doc /* Native tests and a finite traversal model. */
    private import VictoriosNormativeRef::*;
    private import DiagramRequirements::*;

    verification def VerifyDiagramBounds {
        doc /* Exercise the bounds contract through the native host. */
        @VerificationTrace {
            requirementId = "VICTORIOS-DIAGRAM-001";
            subsystem = "diagram";
            status = "runtime";
            targetPhase = "Phase 3";
            component = "userspace/libs/diagram/include/diagram/Geometry.hpp";
            smtProof = "";
            bmcProof = "";
            tlaModel = "";
            runtimeTest = "userspace/libs/diagram/tests/DiagramTest.cpp";
        }
        objective {
            verify requirement req : DiagramBounds;
        }
    }

    verification def VerifyDiagramPick {
        doc /* Exercise the pick contract through the native host. */
        @VerificationTrace {
            requirementId = "VICTORIOS-DIAGRAM-002";
            subsystem = "diagram";
            status = "runtime";
            targetPhase = "Phase 3";
            component = "userspace/libs/diagram/src/Geometry.cpp";
            smtProof = "";
            bmcProof = "";
            tlaModel = "";
            runtimeTest = "userspace/libs/diagram/tests/DiagramTest.cpp";
        }
        objective {
            verify requirement req : DiagramPick;
        }
    }

    verification def VerifyDiagramStorage {
        doc /* Exercise the storage contract through the native host. */
        @VerificationTrace {
            requirementId = "VICTORIOS-DIAGRAM-003";
            subsystem = "diagram";
            status = "runtime";
            targetPhase = "Phase 3";
            component = "userspace/libs/diagram/include/diagram/Graph.hpp";
            smtProof = "";
            bmcProof = "";
            tlaModel = "";
            runtimeTest = "userspace/libs/diagram/tests/DiagramTest.cpp";
        }
        objective {
            verify requirement req : DiagramStorage;
        }
    }

    verification def VerifyDiagramEndpoints {
        doc /* Exercise the endpoints contract through the native host. */
        @VerificationTrace {
            requirementId = "VICTORIOS-DIAGRAM-004";
            subsystem = "diagram";
            status = "runtime";
            targetPhase = "Phase 3";
            component = "userspace/libs/diagram/src/Graph.cpp";
            smtProof = "";
            bmcProof = "";
            tlaModel = "";
            runtimeTest = "userspace/libs/diagram/tests/DiagramTest.cpp";
        }
        objective {
            verify requirement req : DiagramEndpoints;
        }
    }

    verification def VerifyDiagramAdjacency {
        doc /* Exercise the adjacency contract through the native host. */
        @VerificationTrace {
            requirementId = "VICTORIOS-DIAGRAM-005";
            subsystem = "diagram";
            status = "runtime";
            targetPhase = "Phase 3";
            component = "userspace/libs/diagram/include/diagram/Graph.hpp";
            smtProof = "";
            bmcProof = "";
            tlaModel = "";
            runtimeTest = "userspace/libs/diagram/tests/DiagramTest.cpp";
        }
        objective {
            verify requirement req : DiagramAdjacency;
        }
    }

    verification def VerifyDiagramTraversal {
        doc /* Exercise the traversal contract through the native host. */
        @VerificationTrace {
            requirementId = "VICTORIOS-DIAGRAM-006";
            subsystem = "diagram";
            status = "runtime";
            targetPhase = "Phase 3";
            component = "userspace/libs/diagram/src/Graph.cpp";
            smtProof = "";
            bmcProof = "";
            tlaModel = "";
            runtimeTest = "userspace/libs/diagram/tests/DiagramTest.cpp";
        }
        objective {
            verify requirement req : DiagramTraversal;
        }
    }

    verification def VerifyDiagramTermination {
        doc /* Exercise the termination contract through the native host. */
        @VerificationTrace {
            requirementId = "VICTORIOS-DIAGRAM-007";
            subsystem = "diagram";
            status = "verified";
            targetPhase = "Phase 3";
            component = "userspace/libs/diagram/src/Graph.cpp";
            smtProof = "";
            bmcProof = "";
            tlaModel = "userspace/libs/diagram/verification/tla/Traversal.tla";
            runtimeTest = "userspace/libs/diagram/tests/DiagramTest.cpp";
        }
        objective {
            verify requirement req : DiagramTermination;
        }
    }

    verification def VerifyDiagramPosition {
        doc /* Exercise the position contract through the native host. */
        @VerificationTrace {
            requirementId = "VICTORIOS-DIAGRAM-008";
            subsystem = "diagram";
            status = "runtime";
            targetPhase = "Phase 3";
            component = "userspace/libs/diagram/include/diagram/Graph.hpp";
            smtProof = "";
            bmcProof = "";
            tlaModel = "";
            runtimeTest = "userspace/libs/diagram/tests/DiagramTest.cpp";
        }
        objective {
            verify requirement req : DiagramPosition;
        }
    }

    verification def VerifyDiagramLayers {
        doc /* Exercise the layers contract through the native host. */
        @VerificationTrace {
            requirementId = "VICTORIOS-DIAGRAM-009";
            subsystem = "diagram";
            status = "runtime";
            targetPhase = "Phase 3";
            component = "userspace/libs/diagram/src/Layout.cpp";
            smtProof = "";
            bmcProof = "";
            tlaModel = "";
            runtimeTest = "userspace/libs/diagram/tests/DiagramTest.cpp";
        }
        objective {
            verify requirement req : DiagramLayers;
        }
    }

    verification def VerifyDiagramOrder {
        doc /* Exercise the order contract through the native host. */
        @VerificationTrace {
            requirementId = "VICTORIOS-DIAGRAM-010";
            subsystem = "diagram";
            status = "runtime";
            targetPhase = "Phase 3";
            component = "userspace/libs/diagram/src/Layout.cpp";
            smtProof = "";
            bmcProof = "";
            tlaModel = "";
            runtimeTest = "userspace/libs/diagram/tests/DiagramTest.cpp";
        }
        objective {
            verify requirement req : DiagramOrder;
        }
    }
}
