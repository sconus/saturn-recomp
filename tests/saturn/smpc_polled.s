; TEST SMPC commands polled through SF: SETSMEM, SETTIME (1999-12-31 23:59:59), RESDISA, SNDON, then INTBACK status only, read without interrupts
; SATURN pad1=none
; EXPECT r4=0x10 r5=0x4F
; (OREG0: SETTIME done and reset disabled; OREG3: Friday, December)
; EXPECT mem32[0x06000700]=0xC019995C mem32[0x06000704]=0x31235959 mem32[0x06000708]=0x00043400 mem32[0x0600070C]=0x11223344
        .base   0x06004000
start:
        mov.l   p_smpc,r0
        ldc     r0,gbr
        mov.l   v_smem,r1
        mov     #4,r3
        mov.l   p_ireg,r2
s1:     rotl    r1
        rotl    r1
        rotl    r1
        rotl    r1
        rotl    r1
        rotl    r1
        rotl    r1
        rotl    r1
        mov     r1,r0
        mov.b   r0,@r2          ; IREG0-3 = 11 22 33 44
        dt      r3
        bf/s    s1
        add     #2,r2
        mov     #0x17,r4
        bsr     cmd             ; SETSMEM
        nop
        mova    when,r0
        mov     r0,r1
        mov.l   p_ireg,r2
        mov     #7,r3
s2:     mov.b   @r1+,r0
        mov.b   r0,@r2          ; IREG0-6 = the date
        dt      r3
        bf/s    s2
        add     #2,r2
        mov     #0x16,r4
        bsr     cmd             ; SETTIME
        nop
        mov     #0x1A,r4
        bsr     cmd             ; RESDISA
        nop
        mov     #0x06,r4
        bsr     cmd             ; SNDON
        nop
        mov     #1,r0
        mov.b   r0,@(0x01,gbr)  ; IREG0: status
        mov     #0,r0
        mov.b   r0,@(0x03,gbr)  ; IREG1: no pad data
        mov     #-16,r0
        mov.b   r0,@(0x05,gbr)
        mov     #0x10,r4
        bsr     cmd             ; INTBACK
        nop
        mov.l   p_oreg,r1
        mov.l   p_buf,r2
        mov     #16,r3
c3:     mov.b   @r1,r0
        mov.b   r0,@r2
        add     #2,r1
        dt      r3
        bf/s    c3
        add     #1,r2
        mov.b   @(0x5F,gbr),r0
        extu.b  r0,r4           ; OREG31
        mov.b   @(0x61,gbr),r0
        extu.b  r0,r5           ; SR
        mov     #-16,r0
        ldc     r0,sr
        sleep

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
when:   .byte   0x19, 0x99, 0x5C, 0x31, 0x23, 0x59, 0x59
        .align  4
p_smpc: .long   0x20100000
p_ireg: .long   0x20100001
p_oreg: .long   0x20100021
p_buf:  .long   0x26000700
v_smem: .long   0x11223344
