; TEST SMPC INTBACK asked for in V-blank IN, the usual way: the status comes in V-blank, the pads only after V-blank OUT (plans/23); a program that clears its buffer position in V-blank OUT depends on it
; SATURN pad1=0x8C00 pad2=none blank=2000,40,30
; ENTRY h_vbin
; ENTRY h_vbout
; ENTRY h_smpc
; EXPECT r9=3 r13=0x2600060C
; EXPECT mem32[0x06000600]=0x00010203 mem32[0x06000604]=0x00010203 mem32[0x06000608]=0x00010203
; EXPECT mem32[0x06000620]=0xF10273FF
        .base   0x06004000
start:
        mova    vectors,r0
        ldc     r0,vbr
        mov.l   p_icr,r1
        mov     #1,r0
        mov.w   r0,@r1          ; ICR: vectors come from the SCU
        mov.l   p_smpc,r0
        ldc     r0,gbr
        mov.l   p_scu,r12
        mov.l   v_ims,r0
        mov.l   r0,@r12         ; IMS: V-blank IN/OUT and the SMPC
        mov     #0,r9           ; pads received
        mov.l   p_log,r13
        mov     #0,r0
        ldc     r0,sr
loop:   sleep
        mov     r9,r0
        cmp/eq  #3,r0           ; three frames
        bf      loop
        mov.l   v_none,r0
        mov.l   r0,@r12
        mov     #-16,r0
        ldc     r0,sr
        sleep

h_vbin: mov.l   r0,@-r15
        mov     #0,r0
        mov.b   r0,@r13         ; log 0
        add     #1,r13
        mov     #1,r0
        mov.b   r0,@(0x63,gbr)  ; SF = 1
        mov.b   r0,@(0x01,gbr)  ; IREG0: status
        mov     #8,r0
        mov.b   r0,@(0x03,gbr)  ; IREG1: pads too, with the time optimization
        mov     #-16,r0
        mov.b   r0,@(0x05,gbr)
        mov     #0x10,r0
        mov.b   r0,@(0x1F,gbr)  ; INTBACK
        mov     #-2,r0
        mov.l   r0,@(4,r12)
        mov.l   @r15+,r0
        rte
        nop
h_vbout: mov.l  r0,@-r15
        mov     #2,r0
        mov.b   r0,@r13         ; log 2
        add     #1,r13
        mov     #-3,r0
        mov.l   r0,@(4,r12)
        mov.l   @r15+,r0
        rte
        nop
h_smpc: mov.l   r0,@-r15
        mov.l   r1,@-r15
        mov.l   r2,@-r15
        mov.b   @(0x61,gbr),r0  ; SR bit 7: pads
        tst     #0x80,r0
        bf      pads
        mov     #1,r0
        mov.b   r0,@r13         ; log 1: the status
        add     #1,r13
        mov     #-128,r0
        mov.b   r0,@(0x01,gbr)  ; continue
        bra     hs9
        nop
pads:   mov     #3,r0
        mov.b   r0,@r13         ; log 3: the pads
        add     #1,r13
        add     #1,r9
        mov.l   p_pad,r1
        mov.b   @(0x21,gbr),r0
        mov.b   r0,@r1
        add     #1,r1
        mov.b   @(0x23,gbr),r0
        mov.b   r0,@r1
        add     #1,r1
        mov.b   @(0x25,gbr),r0
        mov.b   r0,@r1
        add     #1,r1
        mov.b   @(0x27,gbr),r0
        mov.b   r0,@r1
hs9:    mov.l   v_clr7,r0
        mov.l   r0,@(4,r12)
        mov.l   @r15+,r2
        mov.l   @r15+,r1
        mov.l   @r15+,r0
        rte
        nop
        .align  4
p_icr:  .long   0xFFFFFEE0
p_scu:  .long   0x25FE00A0
v_ims:  .long   0xBF7C
v_none: .long   0xBFFF
v_clr7: .long   0xFFFFFF7F
p_smpc: .long   0x20100000
p_log:  .long   0x26000600
p_pad:  .long   0x26000620
        .align  4
vectors:
        .space  0x40*4
        .long   h_vbin
        .long   h_vbout
        .space  5*4
        .long   h_smpc
