; TEST mode 2 from a program: a channel filter keeps channel 1 (form 2) of a stream, its subheader, size and data, Read File keeping the file number
; DISC mode2 stream=STR.DAT:8:2:5
; EXPECT r8=0x053D r9=4 r10=0x0501 r11=0x2400 r12=1162 r13=0x41484F56 r14=2 r7=8
        .base   0x06004000
start:  mov.l   p_hirq,r5
        mov     #0,r0
        mov.w   r0,@r5          ; HIRQ: all cleared
        mov     #2,r6
        shll8   r6              ; EFLS
        mov.w   c_chdir,r1
        mov     #0,r2
        mov.w   c_ff,r3
        bsr     cdcmd
        mov     #-1,r4
        bsr     waith
        nop
        ; file information of STR.DAT (file 3): FAD, and file number / attribute
        mov.w   c_info,r1
        mov     #0,r2
        mov     #0,r3
        bsr     cdcmd
        mov     #3,r4
        mov.l   p_data,r5
        mov.w   @r5,r7
        extu.w  r7,r7
        shll16  r7
        mov.w   @r5,r0
        extu.w  r0,r0
        or      r0,r7           ; FAD
        mov.w   @r5,r0
        mov.w   @r5,r0
        mov.w   @r5,r0
        mov.w   @r5,r8
        extu.w  r8,r8           ; file number 5, attribute 0x3D (stream)
        mov.w   c_end,r1
        mov     #0,r2
        mov     #0,r3
        bsr     cdcmd
        mov     #0,r4
        ; filter 0: channel 1; CD -> filter 0
        mov.w   c_subh,r1       ; 0x4201: CN 1
        mov     #0,r2
        mov     #0,r3
        bsr     cdcmd
        mov     #0,r4
        mov.w   c_mode,r1
        mov     #0,r2
        mov     #0,r3
        bsr     cdcmd
        mov     #0,r4
        mov.w   c_conn,r1
        mov     #0,r2
        mov     #0,r3
        bsr     cdcmd
        mov     #0,r4
        ; play the 8 sectors, wait for PEND
        mov     r7,r1
        shlr16  r1
        mov.w   c_play,r0
        or      r0,r1
        mov     r7,r2
        mov.w   c_80,r3
        bsr     cdcmd
        mov     #8,r4
        mov     #0x10,r6
        bsr     waith
        nop
        mov.w   c_count,r1
        mov     #0,r2
        mov     #0,r3
        bsr     cdcmd
        mov     #0,r4
        mov     r4,r9           ; 4
        mov.w   c_sinfo,r1
        mov     #0,r2
        mov     #0,r3
        bsr     cdcmd
        mov     #0,r4
        mov     r3,r10          ; file number 5, channel 1
        mov     r4,r11          ; submode audio + form 2, coding 0
        mov.w   c_calc,r1
        mov     #0,r2
        mov     #0,r3
        bsr     cdcmd
        mov     #1,r4
        mov.w   c_size,r1
        mov     #0,r2
        mov     #0,r3
        bsr     cdcmd
        mov     #0,r4
        mov     r2,r12          ; 2324 bytes: 1162 words
        mov.w   c_get,r1
        mov     #0,r2
        mov     #0,r3
        bsr     cdcmd
        mov     #1,r4
        mov.l   p_data,r5
        mov.w   @r5,r13
        extu.w  r13,r13
        shll16  r13
        mov.w   @r5,r0
        extu.w  r0,r0
        or      r0,r13          ; file bytes 2048-2051
        mov.w   c_end,r1
        mov     #0,r2
        mov     #0,r3
        bsr     cdcmd
        mov     #0,r4
        mov     r2,r14          ; 2 words taken
        ; Read File 3 through filter 2: all 8 sectors (file number 5)
        mov     #2,r6
        shll8   r6
        mov.w   c_read,r1
        mov     #0,r2
        mov.w   c_200,r3
        bsr     cdcmd
        mov     #3,r4
        bsr     waith
        nop
        mov.w   c_count,r1
        mov     #0,r2
        mov.w   c_200,r3
        bsr     cdcmd
        mov     #0,r4
        mov     r4,r7           ; 8
        mov     #-16,r0
        ldc     r0,sr
        sleep

c_chdir:  .word 0x7000
c_info:   .word 0x7300
c_end:    .word 0x0600
c_subh:   .word 0x4201
c_mode:   .word 0x4402
c_conn:   .word 0x3000
c_play:   .word 0x1080
c_80:     .word 0x0080
c_count:  .word 0x5100
c_sinfo:  .word 0x5400
c_calc:   .word 0x5200
c_size:   .word 0x5300
c_get:    .word 0x6100
c_read:   .word 0x7400
c_ff:     .word 0x00FF
c_200:    .word 0x0200
        .align  4
p_data: .long   0x25818000

; ---- CD block helpers (the same in every tests/cd program) ----
; cdcmd: r1-r4 to CR1-CR4, wait for CMOK, the response back in r1-r4
; (zero-extended). Uses r0, r5.
cdcmd:  mov.l   p_cr1,r5
        mov.w   r1,@r5
        add     #4,r5
        mov.w   r2,@r5
        add     #4,r5
        mov.w   r3,@r5
        add     #4,r5
        mov.w   r4,@r5
        mov.l   p_hirq,r5
cw:     mov.w   @r5,r0
        tst     #1,r0
        bt      cw
        mov.l   p_cr1,r5
        mov.w   @r5,r1
        extu.w  r1,r1
        add     #4,r5
        mov.w   @r5,r2
        extu.w  r2,r2
        add     #4,r5
        mov.w   @r5,r3
        extu.w  r3,r3
        add     #4,r5
        mov.w   @r5,r4
        rts
        extu.w  r4,r4
; waith: wait for any of the HIRQ bits in r6, then clear them. Uses r0, r5.
waith:  mov.l   p_hirq,r5
wh:     mov.w   @r5,r0
        and     r6,r0
        tst     r0,r0
        bt      wh
        mov     r6,r0
        not     r0,r0
        rts
        mov.w   r0,@r5
        .align  4
p_cr1:  .long   0x25890018
p_hirq: .long   0x25890008
