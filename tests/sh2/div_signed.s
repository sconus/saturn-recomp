; TEST div0s flags and signed 32/16 division (manual's example): -1000 / 7
; EXPECT r1=0xFFFFFF72 r6=1 r7=0 r8=1 r9=0 r10=1 r11=1
start:
        mov     #5,r3
        mov     #-5,r4
        div0s   r3,r4           ; q=1 (r4 negative), m=0, t=1
        stc     sr,r5
        mov     r5,r0
        shlr8   r0
        and     #1,r0
        mov     r0,r6           ; q
        mov     r5,r0
        shlr8   r0
        shlr    r0
        and     #1,r0
        mov     r0,r7           ; m
        movt    r8              ; t
        div0s   r4,r4           ; q=1 m=1 t=0
        movt    r9
        stc     sr,r0
        shlr8   r0
        and     #3,r0
        cmp/eq  #3,r0
        movt    r10
        div0u
        div0s   r4,r3           ; q=0 (r3 positive), m=1, t=1
        movt    r11
        mov.w   num,r1          ; -1000
        mov     #7,r0
        shll16  r0
        exts.w  r1,r1
        xor     r2,r2
        mov     r1,r3
        rotcl   r3
        subc    r2,r1
        div0s   r0,r1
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
        exts.w  r1,r1
        rotcl   r1
        addc    r2,r1
        exts.w  r1,r1
        sleep
num:    .word   -1000
