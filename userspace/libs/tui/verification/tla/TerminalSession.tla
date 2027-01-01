---------------------- MODULE TerminalSession ----------------------
EXTENDS Naturals

VARIABLES mode, cursorHidden, resizePending, signalReceived, restored

vars == <<mode, cursorHidden, resizePending, signalReceived, restored>>

Modes == {"Cooked", "Raw", "Exited"}

Init ==
    /\ mode = "Cooked"
    /\ cursorHidden = FALSE
    /\ resizePending = FALSE
    /\ signalReceived = FALSE
    /\ restored = FALSE

EnterRaw ==
    /\ mode = "Cooked"
    /\ mode' = "Raw"
    /\ cursorHidden' = TRUE
    /\ UNCHANGED <<resizePending, signalReceived, restored>>

ReceiveResize ==
    /\ mode = "Raw"
    /\ resizePending' = TRUE
    /\ UNCHANGED <<mode, cursorHidden, signalReceived, restored>>

ConsumeResize ==
    /\ mode = "Raw"
    /\ resizePending = TRUE
    /\ resizePending' = FALSE
    /\ UNCHANGED <<mode, cursorHidden, signalReceived, restored>>

ReceiveTermSignal ==
    /\ mode = "Raw"
    /\ signalReceived' = TRUE
    /\ UNCHANGED <<mode, cursorHidden, resizePending, restored>>

RestoreAndExit ==
    /\ mode = "Raw"
    /\ mode' = "Exited"
    /\ cursorHidden' = FALSE
    /\ resizePending' = FALSE
    /\ restored' = TRUE
    /\ UNCHANGED <<signalReceived>>

ExitFromCooked ==
    /\ mode = "Cooked"
    /\ mode' = "Exited"
    /\ cursorHidden' = FALSE
    /\ restored' = TRUE
    /\ UNCHANGED <<resizePending, signalReceived>>

Stutter ==
    /\ mode = "Exited"
    /\ UNCHANGED vars

Next ==
    \/ EnterRaw
    \/ ReceiveResize
    \/ ConsumeResize
    \/ ReceiveTermSignal
    \/ RestoreAndExit
    \/ ExitFromCooked
    \/ Stutter

Spec == Init /\ [][Next]_vars

TypeOk ==
    /\ mode \in Modes
    /\ cursorHidden \in BOOLEAN
    /\ resizePending \in BOOLEAN
    /\ signalReceived \in BOOLEAN
    /\ restored \in BOOLEAN

ExitedAlwaysRestored ==
    (mode = "Exited") => (restored /\ ~cursorHidden)

CookedNeverHidesCursor ==
    (mode = "Cooked") => ~cursorHidden
=====================================================================
