; TEST SYS_CHGSYSCK(1) changes the clock: the video chips are reset, the program's own NMI routine sees nothing and is still there afterwards, the SCU mask, SR and stack are kept, and V-blank interrupts go on
; DISC
; EXPECT r9=0 r10=nmi r11=0xBFFE r12=0 r13=1 r14=0 r8=0x06000600
; EXPECT mem32[0x06000600]=1 mem32[0x06000604]=2 mem32[0x06000324]=1 mem32[0x06000608]=0x40
        .base   0x06004000
start:  mov.l   p_box,r8
        mov     #0,r0
        mov.l   r0,@r8
        mov.l   r0,@(4,r8)
        mov.l   p_setsint,r0    ; SYS_SETSINT(11, nmi)
        mov.l   @r0,r0
        mov.l   p_nmi,r5
        jsr     @r0
        mov     #11,r4
        mov.l   p_setuint,r0    ; SYS_SETUINT(0x40, vbi)
        mov.l   @r0,r0
        mov.l   p_vbi,r5
        jsr     @r0
        mov     #0x40,r4
        mov.l   p_setscuim,r0   ; SYS_SETSCUIM: V-blank IN only
        mov.l   @r0,r0
        mov.l   k_mask,r4
        jsr     @r0
        nop
        mov.l   p_tvmd,r1       ; the display on, 320 wide
        mov.l   k_on320,r0
        mov.w   r0,@r1
        mov.l   k_spin,r1       ; about ten frames: time the sound has already played
spin:   dt      r1
        bf      spin
        mov     #0,r0
        mov.l   r0,@(4,r8)
        mov     #0,r0
        ldc     r0,sr           ; the call is made with interrupts on
        mov     r15,r14
        mov.l   p_chgsysck,r0   ; SYS_CHGSYSCK(1)
        mov.l   @r0,r0
        jsr     @r0
        mov     #1,r4
        stc     sr,r12          ; SR as it was (mask 0)
        mov     #-16,r0
        ldc     r0,sr
        mov     #-16,r0
        extu.b  r0,r0
        and     r0,r12
        sub     r15,r14         ; the stack too
        mov.l   @r8,r9          ; our NMI routine was not called
        mov.l   p_tvmd,r1       ; VDP2 was reset
        mov.w   @r1,r2
        mov     r2,r13
        mov.l   p_getsint,r0    ; SYS_GETSINT(11): our routine is back
        mov.l   @r0,r0
        jsr     @r0
        mov     #11,r4
        mov     r0,r10
        mov.l   p_ims,r0
        mov.l   @r0,r11
        ; ask the SMPC which clock it is: OREG10 bit 6
        mov.l   p_smpc,r1
        mov     #1,r0
        mov.b   r0,@(1,r1)      ; IREG0: status
        mov     #0,r0
        mov.b   r0,@(3,r1)      ; IREG1: no pads
        mov     #-16,r0
        mov.b   r0,@(5,r1)      ; IREG2 = 0xF0
        mov     r1,r2
        add     #0x63,r2        ; SF
        mov     #1,r0
        mov.b   r0,@r2
        mov     #0x10,r0
        mov     r1,r3
        add     #0x1F,r3
        mov.b   r0,@r3          ; INTBACK
w1:     mov.b   @r2,r0
        tst     #1,r0
        bf      w1
        mov     r1,r3
        add     #0x35,r3        ; OREG10
        mov.b   @r3,r0
        and     #0x40,r0
        mov.l   r0,@(8,r8)
        ; an NMI of our own reaches our routine
        mov     #1,r0
        mov.b   r0,@r2
        mov     r1,r3
        add     #0x1F,r3
        mov     #0x18,r0        ; NMIREQ
        mov.b   r0,@r3
w2:     mov.l   @r8,r0
        tst     r0,r0
        bt      w2
        ; V-blank interrupts still come, 352 dots wide
        mov.l   p_tvmd,r1
        mov.l   k_on352,r0
        mov.w   r0,@r1
        mov     #0,r0
        mov.l   r0,@(4,r8)
        ldc     r0,sr
w3:     mov.l   @(4,r8),r0
        cmp/eq  #2,r0
        bf      w3
        mov     #-16,r0
        ldc     r0,sr
        mov     r13,r0          ; r13 = 1: TVMD's display bit was off
        shlr8   r0
        tst     #0x80,r0
        movt    r13
        sleep

nmi:    mov.l   r0,@-r15
        mov.l   r1,@-r15
        mov.l   p_box,r1
        mov.l   @r1,r0
        add     #1,r0
        mov.l   r0,@r1
        mov.l   @r15+,r1
        mov.l   @r15+,r0
        rte
        nop

vbi:    mov.l   p_box,r1
        mov.l   @(4,r1),r0
        add     #1,r0
        rts
        mov.l   r0,@(4,r1)

        .align  4
p_box:      .long 0x06000600
p_setuint:  .long 0x06000300
p_setsint:  .long 0x06000310
p_getsint:  .long 0x06000314
p_chgsysck: .long 0x06000320
p_setscuim: .long 0x06000340
p_nmi:      .long nmi
p_vbi:      .long vbi
p_tvmd:     .long 0x25F80000
p_ims:      .long 0x25FE00A0
p_smpc:     .long 0x20100000
k_mask:     .long 0xBFFE
k_on320:    .long 0x8000
k_on352:    .long 0x8001
k_spin:     .long 1200000
