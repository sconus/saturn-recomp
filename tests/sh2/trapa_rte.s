; TEST trapa pushes SR and the return address, rte restores both; rte slot sees the new R15
; ENTRY handler
; EXPECT r2=11 r6=1 r7=0xF0000 r15=0xF0000 mem32[0xEFFFC]=0xF1 mem32[0xEFFF8]=ret cycles=27
; (step 18: 25 + two load-use pauses: mov.l p_vbr,r1 then ldc r1,vbr; mov.l @(4,r15),r0 then or #1,r0)
start:
        mov.l   p_vbr,r1
        ldc     r1,vbr
        mov     #0,r2
        trapa   #33
ret:    add     #1,r2
        movt    r6
        sleep
handler:
        mov.l   @(4,r15),r0
        or      #1,r0
        mov.l   r0,@(4,r15)
        add     #10,r2
        rte
        mov     r15,r7
        .align  4
p_vbr:  .long   vectors
vectors:
        .space  33*4
        .long   handler
