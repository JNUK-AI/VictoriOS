------------------------- MODULE ServiceSupervision -------------------------
EXTENDS Naturals

VARIABLES provState, consState, standbyReady, restarts, genId, emergencyShell

States == {"Stopped", "Starting", "Ready", "Restarting", "Draining", "Failed"}

Init ==
    /\ provState = "Stopped"
    /\ consState = "Stopped"
    /\ standbyReady = TRUE
    /\ restarts = 0
    /\ genId = 2
    /\ emergencyShell = FALSE

StartProvider ==
    /\ provState = "Stopped"
    /\ provState' = "Starting"
    /\ UNCHANGED <<consState, standbyReady, restarts, genId, emergencyShell>>

ProviderReady ==
    /\ provState = "Starting"
    /\ provState' = "Ready"
    /\ UNCHANGED <<consState, standbyReady, restarts, genId, emergencyShell>>

StartConsumer ==
    /\ provState = "Ready"
    /\ consState = "Stopped"
    /\ consState' = "Ready"
    /\ UNCHANGED <<provState, standbyReady, restarts, genId, emergencyShell>>

StandbyCutover ==
    /\ provState = "Ready"
    /\ standbyReady = TRUE
    /\ standbyReady' = FALSE
    /\ provState' = "Ready"
    /\ UNCHANGED <<consState, restarts, genId, emergencyShell>>

ProviderCrashRestart ==
    /\ provState = "Ready"
    /\ standbyReady = FALSE
    /\ restarts < 2
    /\ provState' = "Restarting"
    /\ restarts' = restarts + 1
    /\ UNCHANGED <<consState, standbyReady, genId, emergencyShell>>

ProviderRespawn ==
    /\ provState = "Restarting"
    /\ provState' = "Starting"
    /\ UNCHANGED <<consState, standbyReady, restarts, genId, emergencyShell>>

CriticalRollback ==
    /\ provState = "Ready"
    /\ standbyReady = FALSE
    /\ restarts = 2
    /\ genId = 2
    /\ provState' = "Stopped"
    /\ consState' = "Stopped"
    /\ genId' = 1
    /\ restarts' = 0
    /\ standbyReady' = TRUE
    /\ UNCHANGED emergencyShell

CriticalEmergency ==
    /\ provState = "Ready"
    /\ standbyReady = FALSE
    /\ restarts = 2
    /\ genId = 1
    /\ provState' = "Failed"
    /\ consState' = "Stopped"
    /\ emergencyShell' = TRUE
    /\ UNCHANGED <<standbyReady, restarts, genId>>

DrainConsumer ==
    /\ consState = "Ready"
    /\ consState' = "Draining"
    /\ UNCHANGED <<provState, standbyReady, restarts, genId, emergencyShell>>

StopConsumer ==
    /\ consState = "Draining"
    /\ consState' = "Stopped"
    /\ UNCHANGED <<provState, standbyReady, restarts, genId, emergencyShell>>

DrainProvider ==
    /\ consState = "Stopped"
    /\ provState = "Ready"
    /\ provState' = "Draining"
    /\ UNCHANGED <<consState, standbyReady, restarts, genId, emergencyShell>>

StopProvider ==
    /\ provState = "Draining"
    /\ provState' = "Stopped"
    /\ UNCHANGED <<consState, standbyReady, restarts, genId, emergencyShell>>

Stutter ==
    UNCHANGED <<provState, consState, standbyReady, restarts, genId, emergencyShell>>

Next ==
    \/ StartProvider
    \/ ProviderReady
    \/ StartConsumer
    \/ StandbyCutover
    \/ ProviderCrashRestart
    \/ ProviderRespawn
    \/ CriticalRollback
    \/ CriticalEmergency
    \/ DrainConsumer
    \/ StopConsumer
    \/ DrainProvider
    \/ StopProvider
    \/ Stutter

TypeOK ==
    /\ provState \in States
    /\ consState \in States
    /\ standbyReady \in BOOLEAN
    /\ restarts \in 0..2
    /\ genId \in 1..2
    /\ emergencyShell \in BOOLEAN

RestartBudgetBounded ==
    restarts <= 2

ReverseShutdownOrder ==
    (provState = "Draining") => (consState = "Stopped")

CriticalFailureHandled ==
    (provState = "Failed") => (emergencyShell = TRUE)
=============================================================================
