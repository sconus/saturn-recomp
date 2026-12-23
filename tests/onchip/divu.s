; TEST DIVU: 32/32 and 64/32 signed division, negative values, mirror, overflow flag
; EXPECT r1=0xFFFFFFF2 r2=0xFFFFFFFE r3=0xFFFFFFF2 r4=0x24924924 r5=4 r6=0x24924924
; EXPECT r7=0 r9=1 r10=0x7FFFFFFF r11=1 r12=0x7FFFFFFF r13=0xFFFFFFFD r14=0xFFFFFFFF
start:
        mov.l   p_divu,r8
        mov     #7,r0
        mov.l   r0,@r8          ; DVSR = 7
        mov     #-100,r0
        mov.l   r0,@(4,r8)      ; DVDNT = -100: 32/32
        mov.l   @(4,r8),r1      ; quotient -14
        mov.l   @(16,r8),r2     ; DVDNTH: remainder -2
        mov.l   @(20,r8),r3     ; DVDNTL: quotient -14
        mov     #1,r0
        mov.l   r0,@(16,r8)     ; DVDNTH = 1
        mov     #0,r0
        mov.l   r0,@(20,r8)     ; DVDNTL = 0: 64/32 of 2^32 by 7
        mov.l   @(20,r8),r4
        mov.l   @(16,r8),r5
        mov.l   @(52,r8),r6     ; mirror of DVDNTL at +0x20
        mov.l   @(8,r8),r7      ; DVCR: no overflow yet
        mov     #0,r0
        mov.l   r0,@r8          ; DVSR = 0
        mov     #5,r0
        mov.l   r0,@(4,r8)      ; 5 / 0
        mov.l   @(8,r8),r9      ; OVF
        mov.l   @(20,r8),r10
        mov     #0,r0
        mov.l   r0,@(8,r8)      ; clear OVF
        mov     #1,r0
        mov.l   r0,@r8          ; DVSR = 1
        mov.l   r0,@(16,r8)     ; DVDNTH = 1
        mov     #0,r0
        mov.l   r0,@(20,r8)     ; 2^32 / 1 does not fit: overflow
        mov.l   @(8,r8),r11
        mov.l   @(20,r8),r12
        mov     #3,r0
        mov.l   r0,@r8          ; DVSR = 3
        mov     #-1,r0
        mov.l   r0,@(16,r8)     ; DVDNTH = -1
        mov     #-10,r0
        mov.l   r0,@(20,r8)     ; 64/32: -10 / 3
        mov.l   @(20,r8),r13    ; -3
        mov.l   @(16,r8),r14    ; -1
        sleep
        .align  4
p_divu: .long   0xFFFFFF00
