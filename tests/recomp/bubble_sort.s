; TEST bubble sort of 16 signed longs (nested loops, bf/s), then a weighted checksum
; EXPECT r10=0xFFFFFC18 r11=0x3E8 r12=0x48CB
start:
        mova    data,r0
        mov     r0,r8
        mov     #15,r1
outer:  mov     r8,r2
        mov     r1,r3
inner:  mov.l   @r2,r4
        mov.l   @(4,r2),r5
        cmp/gt  r5,r4
        bf      noswap
        mov.l   r5,@r2
        mov.l   r4,@(4,r2)
noswap: dt      r3
        bf/s    inner
        add     #4,r2
        dt      r1
        bf      outer
        mov.l   @r8,r10
        mov.l   @(60,r8),r11
        mov     r8,r2
        mov     #0,r12
        mov     #1,r6
        mov     #16,r3
sum:    mov.l   @r2+,r4
        mul.l   r6,r4
        sts     macl,r4
        add     r4,r12
        dt      r3
        bf/s    sum
        add     #1,r6
        sleep
        .align  4
data:   .long   5, -3, 100, 7, 0, -50, 42, 42, 9, 1, -1, 64, 1000, -1000, 8, 2
