-------------------- MODULE LineeditSafety --------------------
EXTENDS Naturals

CONSTANTS MaxLen, MaxItems

VARIABLES len, cursor, menuActive, menuIdx, envApproved, envApplied, pluginHashOk, pluginGranted, pluginCalls

vars == <<len, cursor, menuActive, menuIdx, envApproved, envApplied, pluginHashOk, pluginGranted, pluginCalls>>

Init ==
    /\ len = 0
    /\ cursor = 0
    /\ menuActive = FALSE
    /\ menuIdx = 0
    /\ envApproved \in BOOLEAN
    /\ envApplied = FALSE
    /\ pluginHashOk \in BOOLEAN
    /\ pluginGranted \in BOOLEAN
    /\ pluginCalls = 0

InsertChar ==
    /\ len < MaxLen
    /\ len' = len + 1
    /\ cursor' = cursor + 1
    /\ UNCHANGED <<menuActive, menuIdx, envApproved, envApplied, pluginHashOk, pluginGranted, pluginCalls>>

Backspace ==
    /\ cursor > 0
    /\ len > 0
    /\ len' = len - 1
    /\ cursor' = cursor - 1
    /\ UNCHANGED <<menuActive, menuIdx, envApproved, envApplied, pluginHashOk, pluginGranted, pluginCalls>>

MoveLeft ==
    /\ cursor > 0
    /\ cursor' = cursor - 1
    /\ UNCHANGED <<len, menuActive, menuIdx, envApproved, envApplied, pluginHashOk, pluginGranted, pluginCalls>>

MoveRight ==
    /\ cursor < len
    /\ cursor' = cursor + 1
    /\ UNCHANGED <<len, menuActive, menuIdx, envApproved, envApplied, pluginHashOk, pluginGranted, pluginCalls>>

OpenMenu ==
    /\ ~menuActive
    /\ menuActive' = TRUE
    /\ menuIdx' = 0
    /\ UNCHANGED <<len, cursor, envApproved, envApplied, pluginHashOk, pluginGranted, pluginCalls>>

StepMenu ==
    /\ menuActive
    /\ menuIdx' = (menuIdx + 1) % MaxItems
    /\ UNCHANGED <<len, cursor, menuActive, envApproved, envApplied, pluginHashOk, pluginGranted, pluginCalls>>

EnterDir ==
    /\ ~envApplied
    /\ envApplied' = envApproved
    /\ UNCHANGED <<len, cursor, menuActive, menuIdx, envApproved, pluginHashOk, pluginGranted, pluginCalls>>

LeaveDir ==
    /\ envApplied
    /\ envApplied' = FALSE
    /\ UNCHANGED <<len, cursor, menuActive, menuIdx, envApproved, pluginHashOk, pluginGranted, pluginCalls>>

InvokePlugin ==
    /\ pluginHashOk
    /\ pluginGranted
    /\ pluginCalls < 2
    /\ pluginCalls' = pluginCalls + 1
    /\ UNCHANGED <<len, cursor, menuActive, menuIdx, envApproved, envApplied, pluginHashOk, pluginGranted>>

Next ==
    InsertChar \/ Backspace \/ MoveLeft \/ MoveRight \/ OpenMenu \/ StepMenu \/ EnterDir \/ LeaveDir \/ InvokePlugin

Spec == Init /\ [][Next]_vars

CursorInBounds == cursor >= 0 /\ cursor <= len
MenuInBounds == menuActive => (menuIdx >= 0 /\ menuIdx < MaxItems)
EnvOnlyWhenApproved == envApplied => envApproved
PluginOnlyWhenPinnedAndGranted == (pluginCalls > 0) => (pluginHashOk /\ pluginGranted)

=================================================================
