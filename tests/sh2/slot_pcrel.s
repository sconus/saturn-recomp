; TEST PC-relative loads and mova in a delay slot use the slot's own address
; EXPECT r1=0xCAFEF00D r2=0x00005A5A r0=lit
start:
        bra     next
        mov.l   lit,r1
next:   bra     next2
        mov.w   litw,r2
next2:  bra     done
        mova    lit,r0
done:   sleep
        .align  4
lit:    .long   0xCAFEF00D
litw:   .word   0x5A5A
