START:
  add r1, r2
  st r1, [r3]
  ld r4, [r3]
  and r4, r5
  add r4, r6
  add r4, 10
  sub r4, 5
  mul r4, r7
  MuL r8, r9
  div r4, r8
  bz r1, [r2]
  jmp [r3]
foo:
  call r1, [r4]
  call [r5]
  bnz r6, foo
  bnz r7, [r8]
  bz r7, [4]
  ld r10, 100
  ld r10, 0xdeadbeef
  ld r10, 0xb00b1e5
  call lr, some_function
  jmp some_function
  ret
  ill
  .long 0x5a5a5a5a
.literal_table 0x10
hello_string:
.string "Hello, World!", 0
.align 2
some_function:
  add r1, r1
  ret
foo2:
  jmp foo2
  jmp foo3
  .byte 0xff
  .align 2
foo3:
  .long 0xa5a5a5a5
  .long foo3
  .long hello_string
