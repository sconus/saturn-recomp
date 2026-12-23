; TEST the SH-2 alone plays 8-bit samples on slot 3 (OCT -1 interpolation, DISDL 6, right side lowered 9 dB) through the DSP (MIXS 0 x 0.5 to EFREG 0, sent by slot 0) and counts SCSP timer A through the SCU sound request
; SATURN
; SOUND first=16384,11088 0,0 -16384,-11089 0,0 16384,11088 0,0 -16384,-11089 0,0
; ENTRY h_snd
; EXPECT r9=2
        .base   0x06004000
start:
        mova    vectors,r0
        ldc     r0,vbr
        mov.l   p_icr,r1
        mov     #1,r0
        mov.w   r0,@r1          ; ICR: vectors come from the SCU
        ; samples 0x40, 0xC0, 0x40 (16384, -16384, 16384) at 0x1000
        mov.l   p_snd,r1
        mov.w   v_d0,r0
        mov.w   r0,@r1
        mov.w   v_d1,r0
        mov.w   r0,@(2,r1)
        mov.l   p_ims,r12
        mov.w   v_ims,r0
        mov.l   r0,@r12         ; IMS: the sound request only
        mov     #0,r9
        mov     #0,r0
        ldc     r0,sr
        ; the SCSP registers from the table: offset, value; -1 ends
        mov.l   p_scsp,r1
        mova    regs,r0
        mov     r0,r2
set:    mov.w   @r2+,r3
        cmp/pz  r3
        bf      set_done
        mov.w   @r2+,r0
        add     r1,r3
        bra     set
        mov.w   r0,@r3
set_done:
w1:     mov     r9,r0
        cmp/eq  #1,r0
        bf      w1
        mov.l   p_key,r1
        mov.w   v_off,r0
        mov.w   r0,@r1          ; KYONEX with KYONB 0: release
w2:     mov     r9,r0
        cmp/eq  #2,r0
        bf      w2
        mov.w   v_none,r0
        mov.l   r0,@r12
        mov     #-16,r0
        ldc     r0,sr
        sleep

h_snd:  mov.l   r0,@-r15
        mov.l   r1,@-r15
        mov.l   p_mcire,r1
        mov     #0x40,r0
        mov.w   r0,@r1          ; MCIRE: timer A
        mov     #-65,r0
        mov.l   r0,@(4,r12)     ; IST: clear bit 6
        add     #1,r9
        mov.l   @r15+,r1
        mov.l   @r15+,r0
        rte
        nop

v_d0:   .word   0x40C0
v_d1:   .word   0x4000
v_ims:  .word   0xBFBF
v_none: .word   0xBFFF
v_off:  .word   0x1030
        .align  4
regs:   .word   0x0400, 0x000F  ; MVOL 15
        .word   0x0062, 0x1000  ; slot 3: SA 0x1000
        .word   0x0064, 0x0000  ; LSA 0
        .word   0x0066, 0x0002  ; LEA 2
        .word   0x0068, 0x003F  ; EGHOLD, AR 31
        .word   0x006A, 0x3C1F  ; KRS off, DL 0, RR 31
        .word   0x0070, 0x7800  ; OCT -1
        .word   0x0074, 0x0007  ; IMXL 7 to MIXS 0
        .word   0x0076, 0xD300  ; DISDL 6, DIPAN 0x13: right 9 dB lower
        .word   0x0016, 0x00E0  ; slot 0: EFSDL 7 (EFREG 0), centre
        .word   0x0700, 0x4000  ; COEF 0 = 0x800 (0.5)
        .word   0x0802, 0xA800  ; step 0: X = INPUTS (MIXS 0), Y = COEF 0
        .word   0x080C, 0x1000  ; step 1: EFREG 0 = the shifted ACC
        .word   0x042A, 0x0040  ; MCIEB: timer A
        .word   0x0418, 0x0000  ; timer A: 0, every sample (255 samples)
        .word   0x0060, 0x1830  ; KYONEX, KYONB, normal loop, 8-bit
        .word   -1
        .align  4
p_icr:  .long   0xFFFFFEE0
p_ims:  .long   0x25FE00A0
p_snd:  .long   0x25A01000
p_scsp: .long   0x25B00000
p_key:  .long   0x25B00060
p_mcire: .long  0x25B0042E
vectors:
        .space  0x46*4
        .long   h_snd
