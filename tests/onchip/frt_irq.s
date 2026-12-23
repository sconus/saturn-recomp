; TEST FRT compare match A with counter clear: five interrupts, each waking the CPU from SLEEP
; ENTRY h_oci
; EXPECT r9=5 r8=5 r1=1 r2=1 r3=0 r15=0xF0000
start:
        mova    vectors,r0
        ldc     r0,vbr
        mov.l   p_onchip,r0
        ldc     r0,gbr
        mov.l   p_0c00,r0
        mov.w   r0,@(0x60,gbr)  ; IPRB: FRT level 12
        mov.l   p_vcrc,r0
        mov.w   r0,@(0x66,gbr)  ; VCRC: ICI 80, OCI 81
        mov     #0,r0
        mov.b   r0,@(0x16,gbr)  ; TCR: clock / 8
        mov.b   r0,@(0x17,gbr)  ; TOCR: OCRS = 0, writes go to OCRA
        mov.b   r0,@(0x14,gbr)  ; OCRA high
        mov     #49,r0
        mov.b   r0,@(0x15,gbr)  ; OCRA = 49: a match every 50 counts
        mov     #0,r0
        mov.b   r0,@(0x12,gbr)
        mov.b   r0,@(0x13,gbr)  ; FRC = 0
        mov     #1,r0
        mov.b   r0,@(0x11,gbr)  ; FTCSR: CCLRA
        mov     #8,r0
        mov.b   r0,@(0x10,gbr)  ; TIER: OCIAE
        mov     #0,r9
        mov     #0,r8
        mov     #0,r0
        ldc     r0,sr
wait:   sleep                   ; woken by the interrupt
        add     #1,r8
        mov     #5,r0
        cmp/eq  r0,r9
        bf      wait
        mov     #0,r0
        mov.b   r0,@(0x10,gbr)  ; TIER: no interrupts
        mov     #120,r0         ; wait 120 x 4 cycles: one more match, flag only
w2:     dt      r0
        bf      w2
        mov.b   @(0x12,gbr),r0  ; FRC high (latches the low byte)
        mov     r0,r4
        mov.b   @(0x13,gbr),r0
        extu.b  r0,r0
        shll8   r4
        or      r0,r4           ; FRC, at most 49 with the clear
        mov     #50,r0
        cmp/hs  r0,r4
        movt    r3              ; 0
        mov.b   @(0x11,gbr),r0
        mov     r0,r5
        mov     #8,r0
        and     r0,r5           ; OCFA set again
        cmp/eq  r0,r5
        movt    r1
        mov.b   @(0x10,gbr),r0  ; TIER reads back with bit 0 set
        cmp/eq  #1,r0
        movt    r2
        mov     #-16,r0
        ldc     r0,sr
        sleep
h_oci:  mov.l   r0,@-r15
        add     #1,r9
        mov.b   @(0x11,gbr),r0
        and     #0xF7,r0
        mov.b   r0,@(0x11,gbr)  ; clear OCFA (keeps CCLRA)
        mov.l   @r15+,r0
        rte
        nop
        .align  4
p_onchip: .long 0xFFFFFE00
p_0c00: .long   0x0C00
p_vcrc: .long   0x5051
vectors:
        .space  81*4
        .long   h_oci
