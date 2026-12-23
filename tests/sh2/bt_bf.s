; TEST bt and bf taken and not taken, with cycle counts (taken 3, not taken 1)
; EXPECT r1=101 cycles=17
start:
        mov     #0,r1
        clrt
        bt      skip1
        add     #1,r1
skip1:  sett
        bt      skip2
        add     #10,r1
skip2:  bf      skip3
        add     #100,r1
skip3:  clrt
        bf      skip4
        add     #50,r1
skip4:  sleep
