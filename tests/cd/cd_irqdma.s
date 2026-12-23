; TEST the CD interrupt and SCU DMA from DATATRNS: PEND raises A-bus interrupt 0, a range filter keeps 2 of 3 sectors, DMA level 0 moves them to work RAM
; DISC fill=DATA.BIN:5000
; ENTRY cdirq
; EXPECT r9=1 r12=0x10 r13=2 r10=0 r11=2048 r14=0x10
        .base   0x06004000
start:  mov.l   p_hirq,r5
        mov     #0,r0
        mov.w   r0,@r5          ; HIRQ: all cleared
        mov     #0,r9
        mov.l   p_setsint,r0    ; SYS_SETSINT(0x50, cdirq)
        mov.l   @r0,r0
        mov.l   p_cdirq,r5
        jsr     @r0
        mov     #0x50,r4
        ; the FAD of DATA.BIN (file 3) from the file information
        mov     #2,r6
        shll8   r6              ; EFLS
        mov.w   c_chdir,r1
        mov     #0,r2
        mov.w   c_ff,r3
        bsr     cdcmd
        mov     #-1,r4
        bsr     waith
        nop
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
        mov.w   c_end,r1
        mov     #0,r2
        mov     #0,r3
        bsr     cdcmd
        mov     #0,r4
        ; filter 0: FAD range, 2 sectors from the file's first; CD -> filter 0
        mov     r7,r1
        shlr16  r1
        mov.w   c_range,r0
        or      r0,r1
        mov     r7,r2
        mov     #0,r3
        bsr     cdcmd
        mov     #2,r4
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
        ; the CD block's mask: PEND; the SCU: A-bus on
        mov.l   p_mask,r5
        mov     #0x10,r0
        mov.w   r0,@r5
        mov.l   p_aiack,r5
        mov     #1,r0
        mov.l   r0,@r5
        mov.l   p_chgscuim,r0   ; SYS_CHGSCUIM(~0x8000, 0)
        mov.l   @r0,r0
        mov.l   c_abus,r4
        jsr     @r0
        mov     #0,r5
        mov     #0,r0
        ldc     r0,sr
        ; Play: 3 sectors from the file's FAD
        mov     r7,r1
        shlr16  r1
        mov.w   c_play,r0
        or      r0,r1
        mov     r7,r2
        mov.w   c_80,r3
        bsr     cdcmd
        mov     #3,r4
w1:     mov     r9,r0
        cmp/eq  #1,r0
        bf      w1
        mov     #-16,r0
        ldc     r0,sr
        mov.w   c_count,r1
        mov     #0,r2
        mov     #0,r3
        bsr     cdcmd
        mov     #0,r4
        mov     r4,r13          ; 2 sectors kept
        ; Get Sector Data, then SCU DMA level 0: DATATRNS -> 0x06008000
        mov.w   c_get,r1
        mov     #0,r2
        mov     #0,r3
        bsr     cdcmd
        mov     #2,r4
        mov.l   p_d0,r8
        mov.l   p_data,r0
        mov.l   r0,@r8          ; D0R
        mov.l   p_buf,r0
        mov.l   r0,@(4,r8)      ; D0W
        mov.w   c_4096,r0
        mov.l   r0,@(8,r8)      ; D0C
        mov     #2,r0
        mov.l   r0,@(12,r8)     ; D0AD: read add 0, write add 4
        mov     #7,r0
        mov.l   r0,@(20,r8)     ; D0MD: started by GO
        mov.w   c_go,r0
        mov.l   r0,@(16,r8)     ; D0EN
        mov.l   p_ist,r5
        mov.w   c_d0end,r1
w2:     mov.l   @r5,r0
        tst     r1,r0
        bt      w2
        mov.w   c_end,r1
        mov     #0,r2
        mov     #0,r3
        bsr     cdcmd
        mov     #0,r4
        mov     r2,r11          ; 2048 words
        ; 4096 bytes against the pattern byte k = 7k + 0x41
        mov.l   p_buf,r5
        mov.w   c_4096,r2
        mov     #0x41,r1
        mov     #0,r10
ck:     mov.b   @r5+,r0
        extu.b  r0,r0
        extu.b  r1,r3
        add     #7,r1
        cmp/eq  r0,r3
        bt      ck1
        add     #1,r10
ck1:    dt      r2
        bf      ck
        mov     #-16,r0
        ldc     r0,sr
        sleep

; the CD interrupt: note HIRQ's PEND, clear it, clear IST bit 16 and
; accept A-bus interrupts again
cdirq:  mov.l   r0,@-r15
        mov.l   r1,@-r15
        mov.l   p_hirq,r1
        mov.w   @r1,r0
        and     #0x10,r0
        mov     r0,r12
        mov     r0,r14
        mov.w   c_npend,r0
        mov.w   r0,@r1
        mov.l   p_ist,r1
        mov.l   c_n16,r0
        mov.l   r0,@r1
        mov.l   p_aiack,r1
        mov     #1,r0
        mov.l   r0,@r1
        add     #1,r9
        mov.l   @r15+,r1
        mov.l   @r15+,r0
        rte
        nop

c_chdir:  .word 0x7000
c_info:   .word 0x7300
c_end:    .word 0x0600
c_range:  .word 0x4000
c_mode:   .word 0x4440
c_conn:   .word 0x3000
c_play:   .word 0x1080
c_80:     .word 0x0080
c_count:  .word 0x5100
c_get:    .word 0x6100
c_ff:     .word 0x00FF
c_4096:   .word 4096
c_go:     .word 0x0101
c_d0end:  .word 0x0800
c_npend:  .word 0xFFEF
        .align  4
c_abus:     .long 0xFFFF7FFF
c_n16:      .long 0xFFFEFFFF
p_setsint:  .long 0x06000310
p_chgscuim: .long 0x06000344
p_cdirq:    .long cdirq
p_data:     .long 0x25818000
p_mask:     .long 0x2589000C
p_aiack:    .long 0x25FE00A8
p_ist:      .long 0x25FE00A4
p_d0:       .long 0x25FE0000
p_buf:      .long 0x26008000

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
