; TEST bt/s and bf/s: slot runs on both paths, decision made before the slot
; EXPECT r1=46 r2=1 cycles=18
start:
        mov     #0,r1
        sett
        bt/s    t1
        clrt                    ; slot clears T after the decision
        add     #1,r1
t1:     bt/s    t2              ; not taken, slot still runs
        add     #2,r1
        add     #4,r1
t2:     bf/s    t3
        add     #8,r1
        add     #16,r1
t3:     sett
        bf/s    t4
        add     #32,r1
        movt    r2
t4:     sleep
