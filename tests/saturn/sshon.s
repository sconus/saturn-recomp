; TEST SMPC SSHON starts the slave from the reset vector, a second SSHON restarts it from scratch, SSHOFF stops it
; SATURN
; SLAVE slave
; EXPECT mem32[0x06000500]=2 r3=1 r4=3 r5=1 s.r15=0x06002000 r15=0x06004000
        .base   0x06004000
start:
        mov.l   p_smpc,r0
        ldc     r0,gbr
        mov.l   p_box,r8
        mov     #2,r4
        bsr     cmd             ; SSHON
        nop
w1:     mov.l   @r8,r0          ; the slave counts its starts
        cmp/eq  #1,r0
        bf      w1
        mov     #2,r4
        bsr     cmd             ; SSHON again: the slave restarts
        nop
w2:     mov.l   @r8,r0
        cmp/eq  #2,r0
        bf      w2
        mov.l   @(4,r8),r0      ; and it is counting again
        mov     r0,r5
        mov     #3,r4
        bsr     cmd             ; SSHOFF
        nop
        mov.l   @(4,r8),r0
        mov     r0,r1
        mov     #100,r2
sp:     dt      r2
        bf      sp
        mov.l   @(4,r8),r0
        mov     r0,r2
        cmp/eq  r1,r2
        movt    r3              ; the slave's counter stopped
        mov     #0,r0
        cmp/hi  r0,r5
        movt    r5
        mov.b   @(0x5F,gbr),r0
        extu.b  r0,r4           ; OREG31: the last command
        mov     #-16,r0
        ldc     r0,sr
        sleep

; run SMPC command r4 and wait until it is done
cmd:    mov.b   @(0x63,gbr),r0
        tst     #1,r0
        bf      cmd
        mov     #1,r0
        mov.b   r0,@(0x63,gbr)
        mov     r4,r0
        mov.b   r0,@(0x1F,gbr)
c1:     mov.b   @(0x63,gbr),r0
        tst     #1,r0
        bf      c1
        rts
        nop

slave:  mov.l   p_box,r8
        mov.l   @r8,r0
        add     #1,r0
        mov.l   r0,@r8
        mov     #0,r1
sl:     add     #1,r1
        mov.l   r1,@(4,r8)
        bra     sl
        nop
        .align  4
p_smpc: .long   0x20100000
p_box:  .long   0x26000500
