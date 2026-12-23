; TEST div0u/div1: unsigned 32/16 and 32/32 division (manual's examples)
; EXPECT r1=1000 r5=14285
start:
        mov.l   dividend,r1     ; 1000003
        mov.w   divisor,r0      ; 1000
        shll16  r0
        div0u
        div1    r0,r1
        div1    r0,r1
        div1    r0,r1
        div1    r0,r1
        div1    r0,r1
        div1    r0,r1
        div1    r0,r1
        div1    r0,r1
        div1    r0,r1
        div1    r0,r1
        div1    r0,r1
        div1    r0,r1
        div1    r0,r1
        div1    r0,r1
        div1    r0,r1
        div1    r0,r1
        rotcl   r1
        extu.w  r1,r1           ; quotient 1000
        mov.l   n32,r5          ; 100000 / 7
        mov     #7,r0
        mov     #0,r2
        div0u
        rotcl   r5
        div1    r0,r2
        rotcl   r5
        div1    r0,r2
        rotcl   r5
        div1    r0,r2
        rotcl   r5
        div1    r0,r2
        rotcl   r5
        div1    r0,r2
        rotcl   r5
        div1    r0,r2
        rotcl   r5
        div1    r0,r2
        rotcl   r5
        div1    r0,r2
        rotcl   r5
        div1    r0,r2
        rotcl   r5
        div1    r0,r2
        rotcl   r5
        div1    r0,r2
        rotcl   r5
        div1    r0,r2
        rotcl   r5
        div1    r0,r2
        rotcl   r5
        div1    r0,r2
        rotcl   r5
        div1    r0,r2
        rotcl   r5
        div1    r0,r2
        rotcl   r5
        div1    r0,r2
        rotcl   r5
        div1    r0,r2
        rotcl   r5
        div1    r0,r2
        rotcl   r5
        div1    r0,r2
        rotcl   r5
        div1    r0,r2
        rotcl   r5
        div1    r0,r2
        rotcl   r5
        div1    r0,r2
        rotcl   r5
        div1    r0,r2
        rotcl   r5
        div1    r0,r2
        rotcl   r5
        div1    r0,r2
        rotcl   r5
        div1    r0,r2
        rotcl   r5
        div1    r0,r2
        rotcl   r5
        div1    r0,r2
        rotcl   r5
        div1    r0,r2
        rotcl   r5
        div1    r0,r2
        rotcl   r5
        div1    r0,r2
        rotcl   r5              ; quotient 14285
        sleep
        .align  4
dividend: .long 1000003
n32:    .long   100000
divisor: .word  1000
