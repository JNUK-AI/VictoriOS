# Execution boundary

The implementation derives from Warspite issue 0.6 under the [original licence](LICENSE).
The reader decodes version 1 and checks declarations. The flow verifier merges stack types and intersects facts at control flow joins.
Admission completes before construction of the execution state.
The [admission model](verification/tla/Admission.tla) checks ordering and grant conditions on an abstract state machine.
It does not prove the implementation of the decoder.

Each instance owns one immutable module. Use one thread at a time per instance.
Each invocation starts with 65536 units. A nested invocation marks the outer call as reentrant.

Callbacks run synchronously. The host controls the grant table and must bound its own callback costs.
The budget limits virtual operations. The host must separately bound transport size and memory.

The library has no dependency on the Warspite source parser, code generators, Node.js or operating system services.
The batch adapter translates tagged JSON values to the native interface.
The standalone executable alone reads standard input and writes results.
