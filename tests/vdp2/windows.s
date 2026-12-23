; TEST windows: W0 rectangle (borders inside), inside and outside areas, a W1 line window, AND logic, outside past the window's lines
; VDP2
; NBG0 red y 0-63, W0 inside: hole at x 16-47 from y 8
; PIXEL 0,0=F80000 15,8=F80000 16,8=000000 47,63=000000 48,8=F80000 16,7=F80000
; NBG1 green y 64-127, W0 outside: only x 16-47 shows
; PIXEL 16,64=00F800 47,127=00F800 15,64=000000 48,100=000000
; NBG2 blue y 128-191, W0 AND W1 (line window x = y-128 .. y-65): hidden where both
; PIXEL 16,128=000000 47,128=000000 48,128=0000F8 15,128=0000F8 16,140=000000 11,140=0000F8
; PIXEL 21,150=0000F8 22,150=000000 47,150=000000 48,150=0000F8 22,151=0000F8 100,140=0000F8
; NBG3 white y 192-223, W1 outside: lines past W1's last line are outside, so all hidden
; PIXEL 0,192=000000 319,223=000000
;
; Loader: a table of entries written with 16-bit writes
;   .long DEST, COUNT  then COUNT words, padded to 4 bytes   (copy)
;   .long DEST+1, COUNT, VALUE                              (fill)
;   .long 0                                                  (end)
; then the master sleeps with interrupts masked.
        .base   0x06004000
start:  mova    table,r0
        mov     r0,r1
next:   mov.l   @r1+,r2
        tst     r2,r2
        bt      done
        mov.l   @r1+,r3
        mov     r2,r0
        tst     #1,r0
        bf      fill
copy:   mov.w   @r1+,r0
        mov.w   r0,@r2
        dt      r3
        bf/s    copy
        add     #2,r2
        add     #3,r1
        mov     #-4,r0
        and     r0,r1
        bra     next
        nop
fill:   add     #-1,r2
        mov.l   @r1+,r0
fl:     mov.w   r0,@r2
        dt      r3
        bf/s    fl
        add     #2,r2
        bra     next
        nop
done:   sleep
        .align  4
table:
        ; characters 1-4 (16 colours, 32 bytes each): every dot 1, 2, 3, 4
        .long   0x25E00021, 16, 0x1111
        .long   0x25E00041, 16, 0x2222
        .long   0x25E00061, 16, 0x3333
        .long   0x25E00081, 16, 0x4444
        ; pages (1-word names): NBG0 at 0x4000, NBG1 0x6000, NBG2 0x8000, NBG3 0xA000
        .long   0x25E04001, 512, 0x0001     ; NBG0 cell rows 0-7: red
        .long   0x25E06401, 512, 0x0002     ; NBG1 rows 8-15: green
        .long   0x25E08801, 512, 0x0003     ; NBG2 rows 16-23: blue
        .long   0x25E0AC01, 256, 0x0004     ; NBG3 rows 24-27: white
        ; colour RAM: 0 black, 1 red, 2 green, 3 blue, 4 white
        .long   0x25F00000, 5
        .word   0x0000, 0x001F, 0x03E0, 0x7C00, 0x7FFF
        .align  4
        .long   0x25E10200, 128          ; W1 line table, lines 128-191: x = y-128 .. y-65
        .word   0x0000, 0x007E, 0x0002, 0x0080, 0x0004, 0x0082, 0x0006, 0x0084
        .word   0x0008, 0x0086, 0x000A, 0x0088, 0x000C, 0x008A, 0x000E, 0x008C
        .word   0x0010, 0x008E, 0x0012, 0x0090, 0x0014, 0x0092, 0x0016, 0x0094
        .word   0x0018, 0x0096, 0x001A, 0x0098, 0x001C, 0x009A, 0x001E, 0x009C
        .word   0x0020, 0x009E, 0x0022, 0x00A0, 0x0024, 0x00A2, 0x0026, 0x00A4
        .word   0x0028, 0x00A6, 0x002A, 0x00A8, 0x002C, 0x00AA, 0x002E, 0x00AC
        .word   0x0030, 0x00AE, 0x0032, 0x00B0, 0x0034, 0x00B2, 0x0036, 0x00B4
        .word   0x0038, 0x00B6, 0x003A, 0x00B8, 0x003C, 0x00BA, 0x003E, 0x00BC
        .word   0x0040, 0x00BE, 0x0042, 0x00C0, 0x0044, 0x00C2, 0x0046, 0x00C4
        .word   0x0048, 0x00C6, 0x004A, 0x00C8, 0x004C, 0x00CA, 0x004E, 0x00CC
        .word   0x0050, 0x00CE, 0x0052, 0x00D0, 0x0054, 0x00D2, 0x0056, 0x00D4
        .word   0x0058, 0x00D6, 0x005A, 0x00D8, 0x005C, 0x00DA, 0x005E, 0x00DC
        .word   0x0060, 0x00DE, 0x0062, 0x00E0, 0x0064, 0x00E2, 0x0066, 0x00E4
        .word   0x0068, 0x00E6, 0x006A, 0x00E8, 0x006C, 0x00EA, 0x006E, 0x00EC
        .word   0x0070, 0x00EE, 0x0072, 0x00F0, 0x0074, 0x00F2, 0x0076, 0x00F4
        .word   0x0078, 0x00F6, 0x007A, 0x00F8, 0x007C, 0x00FA, 0x007E, 0x00FC
        .align  4
        .long   0x25F80020, 1           ; BGON: all four
        .word   0x000F
        .align  4
        .long   0x25F80030, 4           ; PNCN0-3: 1-word names
        .word   0x8000, 0x8000, 0x8000, 0x8000
        .long   0x25F80040, 8           ; maps: NBG0 2, NBG1 3, NBG2 4, NBG3 5
        .word   0x0202, 0x0202, 0x0303, 0x0303, 0x0404, 0x0404, 0x0505, 0x0505
        .long   0x25F80078, 4           ; NBG0 increments 1.0
        .word   0x0001, 0x0000, 0x0001, 0x0000
        .long   0x25F80088, 4           ; NBG1 increments 1.0
        .word   0x0001, 0x0000, 0x0001, 0x0000
        .long   0x25F800C0, 8           ; W0: x 16-47 (x2), y 8-150; W1: y 128-191, x from the line table
        .word   32, 8, 94, 150, 0, 128, 0, 191
        .long   0x25F800D0, 2           ; WCTLA: NBG0 W0 in, NBG1 W0 out; WCTLB: NBG2 W0&W1 in, NBG3 W1 out
        .word   0x0302, 0x0C8A
        .long   0x25F800DC, 2           ; LWTA1: line window, table at 0x10000
        .word   0x8000, 0x8000
        .long   0x25F800F8, 2           ; PRINA, PRINB: all 1
        .word   0x0101, 0x0101
        .long   0x25F80000, 1           ; TVMD: DISP, 320x224
        .word   0x8000
        .align  4
        .long   0
