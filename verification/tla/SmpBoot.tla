------------------------------ MODULE SmpBoot -------------------------------
EXTENDS Naturals, FiniteSets

CONSTANTS NumAps

Aps == 1..NumAps
AllCpus == 0..NumAps
States == {"Offline", "InitSent", "SipiSent", "Online"}

VARIABLES cpuState, initDone, sipiDone

vars == <<cpuState, initDone, sipiDone>>

TypeOK ==
    /\ cpuState \in [AllCpus -> States]
    /\ initDone \in [Aps -> BOOLEAN]
    /\ sipiDone \in [Aps -> BOOLEAN]

Init ==
    /\ cpuState = [c \in AllCpus |-> IF c = 0 THEN "Online" ELSE "Offline"]
    /\ initDone = [a \in Aps |-> FALSE]
    /\ sipiDone = [a \in Aps |-> FALSE]

SendInit(a) ==
    /\ cpuState[a] = "Offline"
    /\ cpuState' = [cpuState EXCEPT ![a] = "InitSent"]
    /\ initDone' = [initDone EXCEPT ![a] = TRUE]
    /\ UNCHANGED sipiDone

SendSipi(a) ==
    /\ cpuState[a] = "InitSent"
    /\ initDone[a]
    /\ cpuState' = [cpuState EXCEPT ![a] = "SipiSent"]
    /\ sipiDone' = [sipiDone EXCEPT ![a] = TRUE]
    /\ UNCHANGED initDone

ApOnline(a) ==
    /\ cpuState[a] = "SipiSent"
    /\ sipiDone[a]
    /\ cpuState' = [cpuState EXCEPT ![a] = "Online"]
    /\ UNCHANGED <<initDone, sipiDone>>

AllOnline ==
    /\ \A c \in AllCpus : cpuState[c] = "Online"
    /\ UNCHANGED vars

Next ==
    \/ \E a \in Aps : SendInit(a) \/ SendSipi(a) \/ ApOnline(a)
    \/ AllOnline

Spec == Init /\ [][Next]_vars

BspAlwaysOnline == cpuState[0] = "Online"

OnlineCountBounded ==
    Cardinality({c \in AllCpus : cpuState[c] = "Online"}) <= NumAps + 1

ApOnlineRequiresSipi ==
    \A a \in Aps :
        cpuState[a] = "Online" => (initDone[a] /\ sipiDone[a])

=============================================================================
