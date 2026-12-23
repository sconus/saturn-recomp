; TEST bus state controller: BCR1 shows the master, writes need the 0xA55A key, word writes are ignored
; EXPECT r1=0x03F0 r2=0x1234 r3=0x1234 r4=0x5678
start:
        mov.l   p_bcr1,r8
        mov.l   @r8,r1          ; BCR1: master bit clear
        mov.l   p_keyed,r0
        mov.l   r0,@(8,r8)      ; WCR = 0x1234 (keyed)
        mov.l   @(8,r8),r2
        mov.l   p_nokey,r0
        mov.l   r0,@(8,r8)      ; no key: ignored
        mov.l   @(8,r8),r3
        mov.l   p_keyed2,r0
        mov.l   r0,@(8,r8)
        mov     #0x55,r0
        mov.w   r0,@(10,r8)     ; word write: no key, ignored
        mov.l   @(8,r8),r4
        sleep
        .align  4
p_bcr1: .long   0xFFFFFFE0
p_keyed: .long  0xA55A1234
p_nokey: .long  0x00009999
p_keyed2: .long 0xA55A5678
