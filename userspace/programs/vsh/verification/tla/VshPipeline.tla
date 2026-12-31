-------------------- MODULE VshPipeline --------------------
EXTENDS Naturals

CONSTANTS MaxStages

VARIABLES stage, openFds, failed, exitStatus

vars == <<stage, openFds, failed, exitStatus>>

Init ==
    /\ stage = 0
    /\ openFds = 0
    /\ failed = FALSE
    /\ exitStatus = 0

RunBuiltinOk ==
    /\ ~failed
    /\ stage < MaxStages
    /\ openFds = 0
    /\ stage' = stage + 1
    /\ UNCHANGED <<openFds, failed, exitStatus>>

RunExternalOpen ==
    /\ ~failed
    /\ stage < MaxStages
    /\ openFds = 0
    /\ openFds' = 4
    /\ UNCHANGED <<stage, failed, exitStatus>>

RunExternalCloseOk ==
    /\ ~failed
    /\ openFds = 4
    /\ openFds' = 0
    /\ stage' = stage + 1
    /\ UNCHANGED <<failed, exitStatus>>

RunExternalCloseFail ==
    /\ ~failed
    /\ openFds = 4
    /\ openFds' = 0
    /\ failed' = TRUE
    /\ exitStatus' = 1
    /\ UNCHANGED stage

Stop ==
    /\ (stage = MaxStages) \/ failed
    /\ UNCHANGED vars

Next == RunBuiltinOk \/ RunExternalOpen \/ RunExternalCloseOk \/ RunExternalCloseFail \/ Stop

Spec == Init /\ [][Next]_vars /\ WF_vars(RunExternalCloseOk) /\ WF_vars(RunExternalCloseFail)

NoFdLeakAtCompletion == ((stage = MaxStages) \/ failed) => (openFds = 0)
FailClosedStatus == failed => (exitStatus # 0)
StageBounded == stage <= MaxStages

=============================================================
