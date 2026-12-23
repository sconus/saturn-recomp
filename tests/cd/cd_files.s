; TEST the CD file system from a program: change directory, scope, Read File, words through DATATRNS, end transfer, a subdirectory, get-and-delete
; DISC fill=DATA.BIN:5000 fill=SUB/X.DAT:300
; EXPECT r8=3 r9=3 r10=0 r11=2500 r12=1 r13=0 r7=150 r14=0
        .base   0x06004000
start:  mov.l   p_hirq,r5
        mov     #0,r0
        mov.w   r0,@r5          ; HIRQ: all cleared
        mov     #2,r6
        shll8   r6              ; EFLS
        ; change directory to the root (file identifier 0xFFFFFF)
        mov.w   c_chdir,r1
        mov     #0,r2
        mov.w   c_ff,r3
        bsr     cdcmd
        mov     #-1,r4
        bsr     waith
        nop
        mov.w   c_scope,r1
        mov     #0,r2
        mov     #0,r3
        bsr     cdcmd
        mov     #0,r4
        mov     r2,r8           ; files after "." and "..": 3
        ; Read File 3 (DATA.BIN) through filter 0 into partition 0
        mov.w   c_read,r1
        mov     #0,r2
        mov     #0,r3
        bsr     cdcmd
        mov     #3,r4
        bsr     waith
        nop
        mov.w   c_count,r1
        mov     #0,r2
        mov     #0,r3
        bsr     cdcmd
        mov     #0,r4
        mov     r4,r9           ; sectors in partition 0: 3
        ; Get Sector Data: sectors 0-2 of partition 0
        mov.w   c_get,r1
        mov     #0,r2
        mov     #0,r3
        bsr     cdcmd
        mov     #3,r4
        ; 2500 words (the file), each against the pattern byte k = 7k + 0x41
        mov.w   c_2500,r2
        mov     #0,r10
        bsr     check
        nop
        mov.w   c_end,r1
        mov     #0,r2
        mov     #0,r3
        bsr     cdcmd
        mov     #0,r4
        mov     r2,r11          ; words taken: 2500
        ; into SUB (file 4); Read File 2 (X.DAT) into partition 1
        mov.w   c_chdir,r1
        mov     #0,r2
        mov     #0,r3
        bsr     cdcmd
        mov     #4,r4
        bsr     waith
        nop
        mov.w   c_scope,r1
        mov     #0,r2
        mov     #0,r3
        bsr     cdcmd
        mov     #0,r4
        mov     r2,r12          ; 1
        mov.w   c_read,r1
        mov     #0,r2
        mov.w   c_100,r3
        bsr     cdcmd
        mov     #2,r4
        bsr     waith
        nop
        ; Get Then Delete Sector Data: partition 1, 150 words
        mov.w   c_getdel,r1
        mov     #0,r2
        mov.w   c_100,r3
        bsr     cdcmd
        mov     #1,r4
        mov.w   c_150,r2
        mov     #0,r10
        bsr     check
        nop
        mov     r10,r13
        mov.w   c_end,r1
        mov     #0,r2
        mov     #0,r3
        bsr     cdcmd
        mov     #0,r4
        mov     r2,r7           ; 150
        mov.w   c_count,r1
        mov     #0,r2
        mov.w   c_100,r3
        bsr     cdcmd
        mov     #0,r4
        mov     r4,r14          ; partition 1 empty: 0
        mov     #-16,r0
        ldc     r0,sr
        sleep

; check: r2 words from DATATRNS against the pattern, mismatches added to r10
check:  mov.l   p_data,r5
        mov     #0x41,r1
ck:     mov.w   @r5,r0
        extu.w  r0,r0
        extu.b  r1,r3
        shll8   r3
        add     #7,r1
        extu.b  r1,r4
        or      r4,r3
        add     #7,r1
        cmp/eq  r0,r3
        bt      ck1
        add     #1,r10
ck1:    dt      r2
        bf      ck
        rts
        nop

c_chdir:  .word 0x7000
c_scope:  .word 0x7200
c_read:   .word 0x7400
c_count:  .word 0x5100
c_get:    .word 0x6100
c_getdel: .word 0x6300
c_end:    .word 0x0600
c_ff:     .word 0x00FF
c_100:    .word 0x0100
c_2500:   .word 2500
c_150:    .word 150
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
