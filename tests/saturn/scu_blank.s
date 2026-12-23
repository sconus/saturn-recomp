; TEST SCU interrupt routing with the blanking stand-in: V-blank IN/OUT and H-blank handlers, the higher level first when two arrive together, IMS masking at the end
; SATURN blank=500,10,8
; ENTRY h_vbin
; ENTRY h_vbout
; ENTRY h_hbin
; EXPECT r9=3 r10=3 r11=30 r1=4 r13=0x26000624
; EXPECT mem32[0x06000600]=0x02020202 mem32[0x06000604]=0x02020200 mem32[0x06000608]=0x02020102
; EXPECT mem32[0x06000620]=0x02020102
        .base   0x06004000
start:
        mova    vectors,r0
        ldc     r0,vbr
        mov.l   p_icr,r1
        mov     #1,r0
        mov.w   r0,@r1          ; ICR: vectors come from the SCU
        mov.l   p_scu,r12
        mov.l   v_ims,r0
        mov.l   r0,@r12         ; IMS: V-blank IN/OUT and H-blank IN
        mov     #0,r9
        mov     #0,r10
        mov     #0,r11
        mov.l   p_log,r13
        mov     #0,r0
        ldc     r0,sr
loop:   sleep
        mov     r10,r0
        cmp/eq  #3,r0           ; three frames
        bf      loop
        mov.l   @(4,r12),r1     ; IST: only the H-blank bit is left
        mov.l   v_none,r0
        mov.l   r0,@r12         ; IMS: all masked, so the program can end
        mov     #-16,r0
        ldc     r0,sr
        sleep

h_vbin: mov.l   r0,@-r15
        mov     #0,r0
        mov.b   r0,@r13
        add     #1,r13
        add     #1,r9
        mov     #-2,r0
        mov.l   r0,@(4,r12)
        mov.l   @r15+,r0
        rte
        nop
h_vbout: mov.l  r0,@-r15
        mov     #1,r0
        mov.b   r0,@r13
        add     #1,r13
        add     #1,r10
        mov     #-3,r0
        mov.l   r0,@(4,r12)
        mov.l   @r15+,r0
        rte
        nop
h_hbin: mov.l   r0,@-r15
        mov     #2,r0
        mov.b   r0,@r13
        add     #1,r13
        add     #1,r11          ; leaves its IST bit set: the acknowledge
        mov.l   @r15+,r0        ; alone keeps it from firing again
        rte
        nop
        .align  4
p_icr:  .long   0xFFFFFEE0
p_scu:  .long   0x25FE00A0
v_ims:  .long   0xBFF8
v_none: .long   0xBFFF
p_log:  .long   0x26000600
vectors:
        .space  0x40*4
        .long   h_vbin
        .long   h_vbout
        .long   h_hbin
