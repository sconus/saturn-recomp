; TEST dot product with mac.w in a loop, then unsigned 32/32 division by 3 with div1
; EXPECT macl=2040 r5=680
start:
        mova    vec_a,r0
        mov     r0,r1
        mova    vec_b,r0
        mov     r0,r2
        clrmac
        mov     #8,r3
dot:    mac.w   @r1+,@r2+
        dt      r3
        bf      dot
        sts     macl,r5
        mov     #3,r0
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
        rotcl   r5
        sleep
        .align  4
vec_a:  .word   1, 2, 3, 4, 5, 6, 7, 8
vec_b:  .word   10, 20, 30, 40, 50, 60, 70, 80
