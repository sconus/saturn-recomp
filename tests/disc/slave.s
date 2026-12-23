; TEST the slave starts through the BIOS at the entry set with SYS_SETSINT(0x94), with the header's slave stack and VBR 0x06000400; both CPUs add to one counter under SYS_TASSEM/SYS_CLRSEM
; DISC stacks=0x06003000
; EXPECT s.r9=0x06003000 s.r10=0x06000400 mem32[0x06000800]=400 mem32[0x06000804]=1 r9=0 r10=1 r11=0
        .base   0x06004000
start:  mov.l   p_setsint,r0    ; SYS_SETSINT(0x94, slave)
        mov.l   @r0,r0
        mov.l   p_slave,r5
        mov.l   k94,r4
        jsr     @r0
        nop
        mov.l   p_smpc,r0
        ldc     r0,gbr
        mov     #2,r4           ; SSHON
        bsr     cmd
        nop
        bsr     work            ; 200 locked additions
        nop
        mov.l   p_box,r8
w:      mov.l   @(4,r8),r0      ; wait for the slave
        cmp/eq  #1,r0
        bf      w
        ; the semaphore is free again; take it twice
        mov.l   p_tassem,r0
        mov.l   @r0,r0
        jsr     @r0
        mov     #9,r4
        mov     r0,r10          ; 1: got it
        mov.l   p_tassem,r0
        mov.l   @r0,r0
        jsr     @r0
        mov     #9,r4
        mov     r0,r11          ; 0: already held
        mov.l   p_sema,r0
        mov.b   @(8,r0),r0
        extu.b  r0,r9           ; semaphore 8 was cleared: 0
        mov     #-16,r0
        ldc     r0,sr
        sleep

; add 1 to the counter 200 times, each time under semaphore 8, with a
; gap between reading and writing so that unlocked additions get lost
work:   sts.l   pr,@-r15
        mov     #100,r12
        shll    r12             ; 200
wl:     mov.l   p_tassem,r0
        mov.l   @r0,r0
        jsr     @r0
        mov     #8,r4
        tst     r0,r0
        bt      wl              ; not ours yet
        mov.l   p_box,r1
        mov.l   @r1,r2
        mov     #5,r3
gap:    dt      r3
        bf      gap
        add     #1,r2
        mov.l   r2,@r1
        mov.l   p_clrsem,r0
        mov.l   @r0,r0
        jsr     @r0
        mov     #8,r4
        dt      r12
        bf      wl
        lds.l   @r15+,pr
        rts
        nop

slave:  mov     r15,r9
        stc     vbr,r10
        bsr     work
        nop
        mov.l   p_box,r1
        mov     #1,r0
        mov.l   r0,@(4,r1)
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

        .align  4
p_setsint: .long 0x06000310
p_tassem:  .long 0x06000330
p_clrsem:  .long 0x06000334
p_sema:    .long 0x06000B00
p_slave:   .long slave
p_smpc:    .long 0x20100000
p_box:     .long 0x26000800
k94:       .long 0x94
