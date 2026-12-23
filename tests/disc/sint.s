; TEST SYS_SETSINT/SYS_GETSINT: a TRAPA handler ending in RTE, the default vector put back with 0, and an SCU vector taken over from the BIOS routine and handed back; number 0x100 + n is the second CPU's table
; DISC
; SATURN blank=300,4,3
; EXPECT r9=1 r10=own r11=0x000002A0 r12=1 r13=0x00000280 r14=2 mem32[0x06000700]=1 mem32[0x06000704]=1 mem32[0x06000708]=1 mem32[0x0600070C]=fn mem32[0x06000710]=fn
        .base   0x06004000
start:  mov.l   p_box,r8
        mov.l   p_setsint,r0    ; SYS_SETSINT(0x20, trap20)
        mov.l   @r0,r0
        mov.l   p_trap20,r5
        jsr     @r0
        mov     #0x20,r4
        trapa   #0x20           ; counts in the box
        mov.l   p_setsint,r0    ; SYS_SETSINT(0x20, 0): back to the default
        mov.l   @r0,r0
        mov     #0,r5
        jsr     @r0
        mov     #0x20,r4
        trapa   #0x20           ; the BIOS's default: returns at once
        mov.l   @r8,r9          ; still 1
        ; take over V-blank IN (vector 0x40) from the BIOS routine
        mov.l   p_setsint,r0
        mov.l   @r0,r0
        mov.l   p_own,r5
        jsr     @r0
        mov     #0x40,r4
        mov.l   p_getsint,r0
        mov.l   @r0,r0
        jsr     @r0
        mov     #0x40,r4
        mov     r0,r10          ; our handler
        mov.l   p_getsint,r0    ; the pad vector (0x48) still points at the BIOS
        mov.l   @r0,r0
        jsr     @r0
        mov     #0x48,r4
        mov     r0,r11
        mov.l   p_chgscuim,r0   ; unmask V-blank IN
        mov.l   @r0,r0
        mov     #~1,r4
        jsr     @r0
        mov     #0,r5
        mov     #0,r0
        ldc     r0,sr
w1:     mov.l   @(4,r8),r0
        cmp/eq  #1,r0
        bf      w1
        mov     #-16,r0
        ldc     r0,sr
        mov     #1,r12
        mov.l   p_setsint,r0    ; SYS_SETSINT(0x40, 0): the BIOS routine again
        mov.l   @r0,r0
        mov     #0,r5
        jsr     @r0
        mov     #0x40,r4
        mov.l   p_getsint,r0
        mov.l   @r0,r0
        jsr     @r0
        mov     #0x40,r4
        mov     r0,r13
        mov.l   p_setuint,r0    ; and a function through it
        mov.l   @r0,r0
        mov.l   p_fn,r5
        jsr     @r0
        mov     #0x40,r4
        mov     #0,r0
        ldc     r0,sr
w2:     mov.l   @(8,r8),r0
        cmp/eq  #1,r0
        bf      w2
        mov     #-16,r0
        ldc     r0,sr
        mov.l   @(4,r8),r0
        add     #1,r0
        mov     r0,r14          ; own handler ran once: 2
        mov.l   p_setsint,r0    ; SYS_SETSINT(0x143, fn): the slave's vector 0x43
        mov.l   @r0,r0
        mov.l   p_fn,r5
        jsr     @r0
        mov.l   p_n143,r4
        mov.l   p_getsint,r0
        mov.l   @r0,r0
        jsr     @r0
        mov.l   p_n143,r4
        mov.l   r0,@(12,r8)
        mov.l   p_sv43,r1
        mov.l   @r1,r0
        mov.l   r0,@(16,r8)
        sleep

trap20: mov.l   r0,@-r15
        mov.l   r1,@-r15
        mov.l   p_box,r1
        mov.l   @r1,r0
        add     #1,r0
        mov.l   r0,@r1
        mov.l   @r15+,r1
        mov.l   @r15+,r0
        rte
        nop

; our own V-blank handler: clears its IST bit itself and returns with RTE
own:    mov.l   r0,@-r15
        mov.l   r1,@-r15
        mov.l   p_box,r1
        mov.l   @(4,r1),r0
        add     #1,r0
        mov.l   r0,@(4,r1)
        mov.l   p_ist,r1
        mov     #~1,r0
        mov.l   r0,@r1
        mov.l   @r15+,r1
        mov.l   @r15+,r0
        rte
        nop

fn:     mov.l   p_box,r1
        mov     #1,r0
        rts
        mov.l   r0,@(8,r1)

        .align  4
p_box:      .long 0x06000700
p_setsint:  .long 0x06000310
p_getsint:  .long 0x06000314
p_setuint:  .long 0x06000300
p_chgscuim: .long 0x06000344
p_trap20:   .long trap20
p_own:      .long own
p_fn:       .long fn
p_n143:     .long 0x143
p_sv43:     .long 0x0600050C
p_ist:      .long 0x25FE00A4
