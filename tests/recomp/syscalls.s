; TEST trapa as system calls: one handler reads the trap number back from the code
; ENTRY sys
; EXPECT r9=98 r8=0 r10=0xF1 r15=0xF0000
start:
        mova    vectors,r0
        ldc     r0,vbr
        mov     #0,r9
        mov     #3,r8
loop:   trapa   #32
        trapa   #33
        dt      r8
        bf      loop
        stc     sr,r10
        sleep
sys:    mov.l   r0,@-r15
        mov.l   @(4,r15),r0
        add     #-2,r0
        mov.b   @(1,r0),r0
        cmp/eq  #32,r0
        bf      not32
        bra     done
        add     #7,r9
not32:  shll    r9
done:   mov.l   @r15+,r0
        rte
        nop
        .align  4
vectors:
        .space  32*4
        .long   sys, sys
