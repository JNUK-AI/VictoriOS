---------------------- MODULE Admission ----------------------
EXTENDS Naturals
VARIABLES stage, readable, valid, granted, calls
vars == <<stage, readable, valid, granted, calls>>
Init == /\ stage = "pending"
        /\ readable \in BOOLEAN
        /\ valid \in BOOLEAN
        /\ granted \in BOOLEAN
        /\ calls = 0
Decode == /\ stage = "pending"
          /\ stage' = IF readable THEN "decoded" ELSE "denied"
          /\ UNCHANGED <<readable, valid, granted, calls>>
Verify == /\ stage = "decoded"
          /\ stage' = IF valid THEN "ready" ELSE "denied"
          /\ UNCHANGED <<readable, valid, granted, calls>>
Call == /\ stage = "ready"
        /\ stage' = "done"
        /\ calls' = IF granted THEN 1 ELSE 0
        /\ UNCHANGED <<readable, valid, granted>>
Stop == /\ stage \in {"done", "denied"}
        /\ UNCHANGED vars
Next == Decode \/ Verify \/ Call \/ Stop
Spec == Init /\ [][Next]_vars /\ WF_vars(Next)
VerifiedOnly == stage \in {"ready", "done"} => readable /\ valid
GrantedOnly == calls > 0 => readable /\ valid /\ granted
Completion == <>(stage \in {"done", "denied"})
=============================================================
