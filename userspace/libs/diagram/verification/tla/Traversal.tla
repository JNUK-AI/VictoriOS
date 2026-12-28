---------------------- MODULE Traversal ----------------------
EXTENDS FiniteSets, Naturals
VARIABLES pending, visited
vars == <<pending, visited>>
Nodes == {1, 2, 3, 4}
Edges == {<<1, 2>>, <<2, 3>>, <<3, 1>>, <<3, 2>>}
Init == /\ pending = {1}
        /\ visited = {}
Step == \E v \in pending :
    /\ visited' = visited \cup {v}
    /\ pending' = ((pending \ {v}) \cup {w \in Nodes : <<v,w>> \in Edges}) \ visited'
Stop == /\ pending = {}
        /\ UNCHANGED vars
Next == Step \/ Stop
Spec == Init /\ [][Next]_vars /\ WF_vars(Step)
Disjoint == pending \cap visited = {}
Isolated == 4 \notin (pending \cup visited)
Finished == <>(pending = {} /\ visited = {1,2,3})
=============================================================
