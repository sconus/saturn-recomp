; TEST the HLE BIOS hands over with the header's master stack, VBR, interrupts masked, the SCU mask variable, IP.BIN at 0x06002000 and working service calls
; DISC stackm=0x06003F00
; EXPECT r1=0x06003F00 r2=0x06000000 r3=0xBFFF r12=0x53454741 r5=0 r6=0x00000210
; EXPECT r8=0x00000280 r9=0x0600088C r10=0 r11=0x06002000 mem32[0x06000324]=1 mem32[0x06000E00]=1 mem32[0x06000E04]=after
; EXPECT mem32[0x06000E08]=0x06001000
        .base   0x06004000
start:  mov     r15,r1
        stc     vbr,r2
        mov.l   p_mask,r0
        mov.l   @r0,r3
        mov.l   p_ip,r0
        mov.l   @r0,r12         ; "SEGA"
        stc     sr,r5
        mov.l   p_setuint,r0
        mov.l   @r0,r6          ; a trap point in the BIOS area
        mov.l   p_getsint,r0    ; SYS_GETSINT(0x40): the BIOS SCU routine
        mov.l   @r0,r0
        jsr     @r0
        mov     #0x40,r4
        mov     r0,r8
        mov.l   p_getuint,r0    ; SYS_GETUINT(0x41): nothing registered, the empty function (plans/23)
        mov.l   @r0,r0
        mov     #0x41,r4
        jsr     @r0
        nop
        mov     r0,r9
        mov.l   p_chgsysck,r0   ; SYS_CHGSYSCK(1)
        mov.l   @r0,r0
        jsr     @r0
        mov     #1,r4
        mov.l   p_cdplay,r0     ; not provided: counted, returns 0
        mov.l   @r0,r0
        jsr     @r0
        mov     #5,r0
after:  mov     r0,r10
        mov.l   p_ip,r11
        mov     #-16,r0
        ldc     r0,sr
        sleep
        .align  4
p_mask:    .long 0x06000348
p_ip:      .long 0x06002000
p_setuint: .long 0x06000300
p_getuint: .long 0x06000304
p_getsint: .long 0x06000314
p_chgsysck: .long 0x06000320
p_cdplay:  .long 0x0600026C
