; TEST the SH-2 copies a 68000 program into sound RAM and starts it with SNDON; the 68000 plays a square wave, counts timer A interrupts, keys off and raises the SCU sound request
; SATURN
; M68K tone.s68 0x06020000
; SOUND first=4000,4000 4000,4000 -4000,-4000 -4000,-4000 4000,4000 4000,4000 -4000,-4000 -4000,-4000
; ENTRY h_snd
; EXPECT r9=1 mem16[0x05A01000]=5
        .base   0x06004000
start:
        mova    vectors,r0
        ldc     r0,vbr
        mov.l   p_icr,r1
        mov     #1,r0
        mov.w   r0,@r1          ; ICR: vectors come from the SCU
        ; copy the 68000 program into sound RAM, a word at a time
        mov.l   p_prog,r1
        mov.l   p_snd,r2
        mov.w   v_len,r3
copy:   mov.w   @r1+,r0
        mov.w   r0,@r2
        add     #2,r2
        dt      r3
        bf      copy
        mov.l   p_ims,r12
        mov.w   v_ims,r0
        mov.l   r0,@r12         ; IMS: the sound request only
        mov     #0,r9
        mov     #0,r0
        ldc     r0,sr
        mov.l   p_smpc,r0
        ldc     r0,gbr
        mov     #6,r4
        bsr     cmd             ; SNDON
        nop
wait:   mov     r9,r0
        cmp/eq  #1,r0
        bf      wait
        mov.w   v_none,r0
        mov.l   r0,@r12         ; IMS: all masked, so the program can end
        mov     #-16,r0
        ldc     r0,sr
        sleep

h_snd:  mov.l   r0,@-r15
        mov     #-65,r0         ; 0xFFFFFFBF: clear IST bit 6
        mov.l   r0,@(4,r12)
        add     #1,r9
        mov.l   @r15+,r0
        rte
        nop

; run SMPC command r4 and wait until it is done
cmd:    mov.b   @(0x63,gbr),r0
        tst     #1,r0
        bf      cmd
        mov     #1,r0
        mov.b   r0,@(0x63,gbr)
        mov     r4,r0
        mov.b   r0,@(0x1F,gbr)
c1:     mov.b   @(0x63,gbr),r0
        tst     #1,r0
        bf      c1
        rts
        nop

v_len:  .word   0x0300          ; words
v_ims:  .word   0xBFBF
v_none: .word   0xBFFF
        .align  4
p_icr:  .long   0xFFFFFEE0
p_ims:  .long   0x25FE00A0
p_prog: .long   0x06020000
p_snd:  .long   0x25A00000
p_smpc: .long   0x20100000
vectors:
        .space  0x46*4
        .long   h_snd
