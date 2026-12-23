; TEST SYS_SETUINT functions are plain functions (RTS) called by the BIOS SCU routine on V-blank IN and H-blank IN: registers kept, IST cleared, SR and mask from the priority table, then SYS_GETUINT, SYS_CHGSCUIM and SYS_SETSCUIM (lines of 1708 cycles, as on the real machine: since step 18 the BIOS handlers run outside the cache and take longer than the 400 used before)
; DISC
; SATURN blank=1708,10,8
; EXPECT r1=0x13579BDF r2=0x2468ACE0 r3=0x11111111 r11=0x22222222 r5=0x33333333 r6=0x44444444 r7=0x55555555
; EXPECT mem32[0x06000600]=3 mem32[0x06000608]=0 mem32[0x0600060C]=0xF0 mem32[0x06000610]=0xBFFF
; EXPECT mem32[0x06000618]=0xD0 mem32[0x0600061C]=0xBFFE mem32[0x06000620]=vbi mem32[0x06000624]=0xBFFA
; EXPECT mem32[0x06000628]=0xBFFA mem32[0x0600062C]=0xBFFF mem32[0x06000630]=0xBFFF r12=0x12345678 r13=0x87654321
        .base   0x06004000
start:  mov     #-16,r0         ; the BIOS leaves the interrupts on (plans/21)
        ldc     r0,sr
        mov.l   p_box,r8
        mov.l   p_setuint,r0    ; SYS_SETUINT(0x40, vbi)
        mov.l   @r0,r0
        mov.l   p_vbi,r5
        jsr     @r0
        mov     #0x40,r4
        mov.l   p_setuint,r0    ; SYS_SETUINT(0x42, hbi)
        mov.l   @r0,r0
        mov.l   p_hbi,r5
        jsr     @r0
        mov     #0x42,r4
        mov.l   p_getuint,r0    ; SYS_GETUINT(0x40)
        mov.l   @r0,r0
        jsr     @r0
        mov     #0x40,r4
        mov.l   r0,@(0x20,r8)
        mov.l   p_chgscuim,r0   ; SYS_CHGSCUIM(~5, 0): unmask V-blank IN and H-blank IN
        mov.l   @r0,r0
        mov     #~5,r4
        jsr     @r0
        mov     #0,r5
        mov.l   p_mask,r0
        mov.l   @r0,r0
        mov.l   r0,@(0x24,r8)
        ; registers the interrupted code relies on
        mov.l   k1,r1
        mov.l   k2,r2
        mov.l   k3,r3
        mov.l   k4,r4
        mov.l   k5,r5
        mov.l   k6,r6
        mov.l   k7,r7
        mov.l   k12,r0
        lds     r0,mach
        mov.l   k13,r0
        lds     r0,macl
        mov     #0,r0
        ldc     r0,sr           ; interrupts on
wait:   mov.l   @r8,r0          ; until three V-blanks
        cmp/eq  #3,r0
        bf      wait
        mov     r4,r11          ; r4 is the next call's argument
        mov     #-16,r0
        ldc     r0,sr
        mov.l   p_ims,r0        ; the mask is back after each routine
        mov.l   @r0,r0
        mov.l   r0,@(0x28,r8)
        mov.l   p_setscuim,r0   ; SYS_SETSCUIM(0xBFFF)
        mov.l   @r0,r0
        mov.l   kmask,r4
        jsr     @r0
        nop
        mov.l   p_mask,r0
        mov.l   @r0,r0
        mov.l   r0,@(0x2C,r8)
        mov.l   p_ims,r0
        mov.l   @r0,r0
        mov.l   r0,@(0x30,r8)
        sts     mach,r12
        sts     macl,r13
        sleep

; V-blank IN: a C function. It counts, looks at IST, SR and the mask,
; and changes every register a C function may change.
vbi:    mov.l   p_box,r1
        mov.l   @r1,r0
        add     #1,r0
        mov.l   r0,@r1
        mov.l   p_ist,r2
        mov.l   @r2,r0
        and     #1,r0
        mov.l   r0,@(8,r1)      ; IST bit 0 already cleared by the BIOS
        stc     sr,r0
        and     #0xF0,r0
        mov.l   r0,@(0x0C,r1)
        mov.l   p_ims,r2
        mov.l   @r2,r0
        mov.l   r0,@(0x10,r1)
        sts.l   pr,@-r15
        bsr     clobber
        nop
        lds.l   @r15+,pr
        rts
        nop

; H-blank IN
hbi:    mov.l   p_box,r1
        stc     sr,r0
        and     #0xF0,r0
        mov.l   r0,@(0x18,r1)
        mov.l   p_ims,r2
        mov.l   @r2,r0
        mov.l   r0,@(0x1C,r1)
        sts.l   pr,@-r15
        bsr     clobber
        nop
        lds.l   @r15+,pr
        rts
        nop

clobber:
        mov     #-1,r0
        mov     r0,r1
        mov     r0,r2
        mov     r0,r3
        mov     r0,r4
        mov     r0,r5
        mov     r0,r6
        mov     r0,r7
        lds     r0,mach
        lds     r0,macl
        ldc     r0,gbr
        rts
        nop

        .align  4
p_box:      .long 0x06000600
p_setuint:  .long 0x06000300
p_getuint:  .long 0x06000304
p_chgscuim: .long 0x06000344
p_setscuim: .long 0x06000340
p_mask:     .long 0x06000348
p_vbi:      .long vbi
p_hbi:      .long hbi
p_ims:      .long 0x25FE00A0
p_ist:      .long 0x25FE00A4
kmask:      .long 0xBFFF
k1: .long 0x13579BDF
k2: .long 0x2468ACE0
k3: .long 0x11111111
k4: .long 0x22222222
k5: .long 0x33333333
k6: .long 0x44444444
k7: .long 0x55555555
k12: .long 0x12345678
k13: .long 0x87654321
