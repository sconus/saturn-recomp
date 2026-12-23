; TEST DIVU overflow interrupt: IPRA level, VCRDIV vector, taken at the next event point with the mask raised to its level
; ENTRY h_div
; EXPECT r9=1 r10=0x10 r1=0x2F r11=2 r15=0xF0000 sr=0x3F0
start:
        mova    vectors,r0
        ldc     r0,vbr
        mov.l   p_onchip,r0
        ldc     r0,gbr
        mov.l   p_a000,r0
        mov.w   r0,@(0xE2,gbr)  ; IPRA: DIVU level 1, just above the mask of 0
        mov     #72,r0
        mov.l   r0,@(0x10C,gbr) ; VCRDIV = 72
        mov     #2,r0
        mov.l   r0,@(0x108,gbr) ; DVCR: OVFIE
        mov     #0,r9
        mov     #0,r0
        ldc     r0,sr           ; unmask all levels
        mov.l   r0,@(0x100,gbr) ; DVSR = 0
        mov     #5,r0
        mov.l   r0,@(0x104,gbr) ; 5 / 0: overflow, interrupt request
        mov.l   @(0x114,gbr),r0 ; the interrupt is taken before this load; with OVFIE the quotient is not saturated: 5 after three division steps
        mov     r0,r1
        mov.l   @(0x108,gbr),r0
        mov     r0,r11          ; the handler cleared OVF
        mov     #-16,r0
        ldc     r0,sr           ; mask everything again
        sleep
h_div:  mov.l   r0,@-r15
        add     #1,r9
        stc     sr,r10
        mov     #2,r0
        mov.l   r0,@(0x108,gbr) ; clear OVF, keep OVFIE
        mov.l   @r15+,r0
        rte
        nop
        .align  4
p_onchip: .long 0xFFFFFE00
p_a000: .long   0x1000
vectors:
        .space  72*4
        .long   h_div
