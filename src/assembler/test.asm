.ORIGIN 0x1000

STRING:
  .ASCIZ "Hello, World!\n"

START:
  ld r0, 123
  ld r1, 0x5
  st r1, [r2]
  syscall 0x1  ; Print integer in r1
  syscall 0x64 ; Exit program

