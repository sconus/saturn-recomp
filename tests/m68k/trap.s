; TEST trap #0, trap #15, trapv not taken and taken, rte; clocks
; VECTOR 32 t0
; VECTOR 47 t15
; VECTOR 7 tv
; EXPECT d0=1 d1=2 d2=3 sp=$FFF00 cycles=234 exceptions=3 pc=done
        .base   $1000
start:  trap    #0                      ; 34 + 4 + 20
        trap    #15                     ; 34 + 4 + 20
        trapv                           ;  4
        move    #$02,ccr                ; 16
        trapv                           ; 34 + 4 + 20
done:   bra.s   done
t0:     moveq   #1,d0
        rte
t15:    moveq   #2,d1
        rte
tv:     moveq   #3,d2
        rte
