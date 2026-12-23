; TEST SCU timers 0 and 1 with the real display timing: timer 0 on line count 2, timer 1 forty cycles later and only on that line (T1MD bit 8), V-blank OUT clearing the count; the log of two frames
; ENTRY h_vbout
; ENTRY h_t0
; ENTRY h_t1
; EXPECT r9=2 r10=2 r11=2
; EXPECT mem32[0x06000600]=0x03040103 mem32[0x06000604]=0x04010000
        .base   0x06004000
start:
        mova    vectors,r0
        ldc     r0,vbr
        mov.l   p_icr,r1
        mov     #1,r0
        mov.w   r0,@r1          ; ICR: vectors come from the SCU
        mov.l   p_scu,r12       ; T0C, then T1S +4, T1MD +8, IMS +16, IST +20
        mov     #2,r0
        mov.l   r0,@r12         ; T0C = 2: the second H-blank IN of a frame
        mov     #10,r0
        mov.l   r0,@(4,r12)     ; T1S = 10: 40 cycles
        mov.w   v_t1md,r0
        mov.l   r0,@(8,r12)     ; T1MD: timers on, timer 1 on the timer 0 line only
        mov.w   v_ims,r0
        mov.l   r0,@(16,r12)    ; IMS: V-blank OUT, timer 0, timer 1
        mov     #0,r9
        mov     #0,r10
        mov     #0,r11
        mov.l   p_log,r13
        mov     #0,r0
        ldc     r0,sr
loop:   mov     r9,r0
        cmp/eq  #2,r0           ; two V-blank OUTs
        bf      loop
        mov.w   v_none,r0
        mov.l   r0,@(16,r12)    ; IMS: all masked, so the program can end
        mov     #-16,r0
        ldc     r0,sr
        sleep

h_vbout: mov.l  r0,@-r15
        mov     #1,r0
        mov.b   r0,@r13
        add     #1,r13
        add     #1,r9
        mov     #-3,r0
        mov.l   r0,@(20,r12)
        mov.l   @r15+,r0
        rte
        nop
h_t0:   mov.l   r0,@-r15
        mov     #3,r0
        mov.b   r0,@r13
        add     #1,r13
        add     #1,r10
        mov     #-9,r0
        mov.l   r0,@(20,r12)
        mov.l   @r15+,r0
        rte
        nop
h_t1:   mov.l   r0,@-r15
        mov     #4,r0
        mov.b   r0,@r13
        add     #1,r13
        add     #1,r11
        mov     #-17,r0
        mov.l   r0,@(20,r12)
        mov.l   @r15+,r0
        rte
        nop
v_t1md: .word   0x0101
v_ims:  .word   0xBFE5
v_none: .word   0xBFFF
        .align  4
p_icr:  .long   0xFFFFFEE0
p_scu:  .long   0x25FE0090
p_log:  .long   0x26000600
vectors:
        .space  0x41*4
        .long   h_vbout
        .long   0
        .long   h_t0
        .long   h_t1
