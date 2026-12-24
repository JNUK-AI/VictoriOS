--------------------------- MODULE IpcRendezvous ----------------------------
EXTENDS Naturals, Sequences, FiniteSets

CONSTANTS NumClients, NumServers

Clients == 1..NumClients
Servers == (NumClients + 1)..(NumClients + NumServers)
Threads == Clients \cup Servers
States == {"Ready", "BlockedSend", "BlockedRecv", "WaitingReply"}

VARIABLES state, sendQ, recvQ, replyTarget

vars == <<state, sendQ, recvQ, replyTarget>>

InSeq(s, x) == \E i \in 1..Len(s) : s[i] = x

TypeOK ==
    /\ state \in [Threads -> States]
    /\ sendQ \in Seq(Threads)
    /\ recvQ \in Seq(Threads)
    /\ replyTarget \in [Threads -> 0..(NumClients + NumServers)]

Init ==
    /\ state = [t \in Threads |-> "Ready"]
    /\ sendQ = <<>>
    /\ recvQ = <<>>
    /\ replyTarget = [t \in Threads |-> 0]

Send(t) ==
    /\ t \in Clients
    /\ state[t] = "Ready"
    /\ replyTarget[t] = 0
    /\ IF Len(recvQ) > 0
       THEN LET r == Head(recvQ)
            IN /\ recvQ' = Tail(recvQ)
               /\ state' = [state EXCEPT ![r] = "Ready"]
               /\ UNCHANGED <<sendQ, replyTarget>>
       ELSE /\ Len(sendQ) < Cardinality(Threads)
            /\ ~InSeq(sendQ, t)
            /\ sendQ' = Append(sendQ, t)
            /\ state' = [state EXCEPT ![t] = "BlockedSend"]
            /\ UNCHANGED <<recvQ, replyTarget>>

Call(t) ==
    /\ t \in Clients
    /\ state[t] = "Ready"
    /\ replyTarget[t] = 0
    /\ IF Len(recvQ) > 0
       THEN LET r == Head(recvQ)
            IN /\ recvQ' = Tail(recvQ)
               /\ state' = [state EXCEPT ![r] = "Ready", ![t] = "WaitingReply"]
               /\ replyTarget' = [replyTarget EXCEPT ![r] = t]
               /\ UNCHANGED sendQ
       ELSE /\ Len(sendQ) < Cardinality(Threads)
            /\ ~InSeq(sendQ, t)
            /\ sendQ' = Append(sendQ, t)
            /\ state' = [state EXCEPT ![t] = "WaitingReply"]
            /\ UNCHANGED <<recvQ, replyTarget>>

Receive(t) ==
    /\ t \in Servers
    /\ state[t] = "Ready"
    /\ replyTarget[t] = 0
    /\ IF Len(sendQ) > 0
       THEN LET s == Head(sendQ)
            IN /\ sendQ' = Tail(sendQ)
               /\ IF state[s] = "WaitingReply"
                  THEN /\ replyTarget' = [replyTarget EXCEPT ![t] = s]
                       /\ UNCHANGED <<state, recvQ>>
                  ELSE /\ state' = [state EXCEPT ![s] = "Ready"]
                       /\ UNCHANGED <<recvQ, replyTarget>>
       ELSE /\ Len(recvQ) < Cardinality(Threads)
            /\ ~InSeq(recvQ, t)
            /\ recvQ' = Append(recvQ, t)
            /\ state' = [state EXCEPT ![t] = "BlockedRecv"]
            /\ UNCHANGED <<sendQ, replyTarget>>

Reply(t) ==
    /\ t \in Servers
    /\ state[t] = "Ready"
    /\ replyTarget[t] /= 0
    /\ LET c == replyTarget[t]
       IN /\ state[c] = "WaitingReply"
          /\ state' = [state EXCEPT ![c] = "Ready"]
          /\ replyTarget' = [replyTarget EXCEPT ![t] = 0]
          /\ UNCHANGED <<sendQ, recvQ>>

Next ==
    \/ (\E c \in Clients : Send(c) \/ Call(c))
    \/ (\E s \in Servers : Receive(s) \/ Reply(s))

Spec == Init /\ [][Next]_vars

QueuesBounded ==
    /\ Len(sendQ) <= Cardinality(Threads)
    /\ Len(recvQ) <= Cardinality(Threads)

DisjointWaitQueues ==
    ~(Len(sendQ) > 0 /\ Len(recvQ) > 0)

NoOrphanedReply ==
    \A t \in Threads :
        replyTarget[t] /= 0 => state[replyTarget[t]] = "WaitingReply"

=============================================================================
