; TEST on a disc with three files the first-read file is the first in the root directory (MAIN.BIN before ZDATA.BIN and ZZ.TXT), loaded alone at its address
; DISC name=MAIN.BIN fill=ZDATA.BIN:5000 fill=ZZ.TXT:100
; EXPECT r1=0x600DF00D mem32[end]=0 mem32[0x06002060]=0x53415455
        .base   0x06004000
start:  mov.l   good,r1
        mov     #-16,r0
        ldc     r0,sr
        sleep
        .align  4
good:   .long   0x600DF00D
end:
