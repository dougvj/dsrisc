add r1, r2
st r1, [r3]
ld r4, [r3]
and r4, r5
add r4, r6
add r4, 0xa
sub r4, 0x5
mul r4, r7
mul r8, r9
div r4, r8
bz r1, [r2]
jmp [r3]
call r1, [r4]
call [r5] ; call r31, [r5]
bnz r6, [-6] ; +/i PC
bnz r7, [r8]
bz r7, [4] ; +/i PC
ld r10, 0x64
ld r0, [28]; +/i PC
ld r0, [32]; +/i PC
call r31, [-22] ; +/i PC
jmp [40]
ret ; jmp [r31]
ill
.word 0x5A5A ; unknown/illegal instruction
.word 0x5A5A ; unknown/illegal instruction
shr r23, 0xf
ld r30, 0xAD
.word 0xB1E5 ; unknown/illegal instruction
ld r24, [r0]
ill
ill
ill
ill
bnz r10, [16] ; +/i PC
bgt r3, [24] ; +/i PC
pop r3, [r15]
bge r25, [r0]
ble r19, [30] ; +/i PC
bnz r3, [24] ; +/i PC
.word 0x0021 ; unknown/illegal instruction
ill
add r1, r1
ret ; jmp [r31]
jmp [-2]
jmp [4]
.word 0x00FF ; unknown/illegal instruction
ill
sub r13, 0x5
sub r13, 0x5
