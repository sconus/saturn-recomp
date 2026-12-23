; TEST front end recording check (not a disc test: it never ends). The back screen has one colour
; per line: lines 0-79 red, 80-159 green, 160-255 blue. The picture is 320x224 until the 60th
; V-blank, then 352x240 until the 120th, then 704x480 (double-density interlace), so a movie of it
; changes size twice and must keep 1280x960 with each picture placed right. Run by satview --record
; in scripts/check.sh (plans/16-record-screenshots.md).
; DISC
        .base   0x06004000
start:  mov.l   p_vdp2,r8
        mov.l   p_tab,r4
        mov.w   c_red,r1
        mov     #80,r3
        bsr     fill
        nop
        mov.w   c_green,r1
        mov     #80,r3
        bsr     fill
        nop
        mov.w   c_blue,r1
        mov     #96,r3
        bsr     fill
        nop
        mov.l   p_bkta,r1
        mov.w   c_8000,r0
        mov.w   r0,@r1          ; BKTAU: a colour per line
        mov.w   c_0800,r0
        mov.w   r0,@(2,r1)      ; BKTAL: table at VRAM 0x1000
        mov.w   c_8000,r0
        mov.w   r0,@r8          ; TVMD: DISP, 320x224
        mov     #0,r9           ; V-blanks seen

loop:
w1:     mov.w   @(4,r8),r0      ; TVSTAT: wait while in V-blank
        tst     #8,r0
        bf      w1
w2:     mov.w   @(4,r8),r0      ; then for the next V-blank to start
        tst     #8,r0
        bt      w2
        add     #1,r9
        mov     #60,r0
        cmp/eq  r0,r9
        bf      n1
        mov.w   c_8011,r0
        mov.w   r0,@r8          ; TVMD: 352x240
n1:     mov     #120,r0
        cmp/eq  r0,r9
        bf      loop
        mov.w   c_80d3,r0
        mov.w   r0,@r8          ; TVMD: 704x480, double-density interlace
        bra     loop
        nop

; r3 lines of colour r1 from r4 (advanced)
fill:   mov.w   r1,@r4
        dt      r3
        bf/s    fill
        add     #2,r4
        rts
        nop

c_8000: .word   0x8000
c_0800: .word   0x0800
c_8011: .word   0x8011
c_80d3: .word   0x80D3
c_red:  .word   0x001F
c_green: .word  0x03E0
c_blue: .word   0x7C00
        .align  4
p_vdp2: .long   0x25F80000
p_bkta: .long   0x25F800AC
p_tab:  .long   0x25E01000
