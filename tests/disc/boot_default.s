; TEST with stacks 0 in IP.BIN the BIOS uses the default stacks (master 0x06002000, slave 0x06001000)
; DISC
; EXPECT r1=0x06002000 r2=0x06001000 r3=0x06001000
        .base   0x06004000
start:  mov     r15,r1
        mov.l   p_stack_s,r0
        mov.l   @r0,r2
        mov.l   p_bios4,r0          ; the slave reset vector's stack
        mov.l   @r0,r3
        mov     #-16,r0
        ldc     r0,sr
        sleep
        .align  4
p_stack_s: .long 0x06000E08
p_bios4:   .long 0x00000004
