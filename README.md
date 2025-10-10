# Doug's Simple RISC

This is a very simple 32-bit RISC architecture for educational purposes

## Specification

### Registers
THere are 32 general purpose registers, R0-R31. There are no special purpose registers, although
by convention R31 is used as the link register for function calls and R30 is used as the stack pointer,
sp and lr are just aliases for these registers.


### Instruction Format
Intructions are 16 bits long. There are 3 instruction formats, the first is
a 3 bit opcode followed by a 5 bit destination register and an 8 bit immediate value.
There are only two instructions in this format, load immediate and load from PC-relative address.

The second format is a 6 bit opcode followed by a 5 bit destination register and a 5 bit source register or immediate value. THis is the overwhelming majority of instructions

The final format is a 6 bit opcode followed by a 10 bit immediate value. This is used for unconditional jumps.


#### Specialized Load Instructions

There are two specialized load instructions that use only 3 bits for the opcode,
allowing for a larger immediate value. 110 is load immediate followed by
a 4-bit register and a 9-bit immediate value:

Load immediate:
LD- 110rrrrriiiiiiii
Where rrrrr is the destination register and iiiiiiii is a signed 8-bit immediate value (-128 to +127), so the result is always sign-extended to 32 bits
Load from PC-relative address:
LD - 111rrrrriiiiiiii
Where rrrrr is the destination register and iiiiiiii is a signed 8-bit displacement value (-128 to +127). The effective load address is calculated as the current PC + (immediate value * 4).

Note that this effectively leaves 48 opcodes for other instructions, since the
first 2 bits at 11 blocks off 16 opcodes in the 6-bit opcode space.

The rest of the instructions are in this format:
ooooooaaaaabbbbb
Where oooooo is the 6-bit opcode (exluding a leading 0b11 for the above loads), aaaaa is a 5-bit destination register, and bbbbb is a 5-bit source register or immediate value and occasionally another destination register.

### Special Instructions

0x00: 000000xxxxxxxxxx - ILL: Illegal instruction. This instruction causes an illegal instruction exception and will always be so, 0s are never a valid instruction.

### Load/Store + Stack + System Instructions

0x01: 0000010000000000 - RETI Return from interrupt or syscall. This instruction restores the PC from the Interrupt Link Register (ILR).
0x02: 000010aaaaabbbbb - LD Load long word from memory address in register bbbb into register aaaa
0x04: 000100aaaaabbbbb - LD.W Load unsigned word from memory address in register bbbb into register aaaa
0x06: 000110aaaaabbbbb - LD.B Load unsigned byte from memory address in register bbbb into register aaaa
0x08: 001000aaaaabbbbb - LD.SW Load word from memory address in register b into register a and sign extned (so the register is sign-extended)
0x09: 001001aaaaabbbbb - LD.SB signed byte from memory address in register b into register a (so the register is sign-extended)
0x03: 000011aaaaabbbbb - ST Store long word from register aaaa into memory address in register bbbb
0x05: 000101aaaaabbbbb - ST.W Store unsigned word from register aaaa into memory address in register bbbb
0x07: 000111aaaaabbbbb - ST.B Store byte from register a into memory address in register b
0x0A: 001010aaaaabbbbb - PUSH: Store contents of register aaaaa onto the location pointed to bbbbb and decrement bbbbb by 4
0x0B: 001011aaaaabbbbb - POP: Increment bbbbb by 4 and load contents from the location pointed to by bbbbb into register aaaaa
0x0C: 001100aaaaammmmm - MOVM Move value from machine register mmmmm to register aaaaa (machine registers are M0-M31
        and include interrupt control, vector table base, etc)
0x0D: 001101aaaaammmmm - MOVM Move value from register aaaaa to machine register mmmmm (machine registers are M0-M31)
0x0E: 001110iiiiiiiiii - SYSCALL: Perform a system call with the 10-bit syscall immediate value iiiiiiii.
0x0F: 00111100000bbbbb - SYSCALL: Perform a system call with the syscall number in register bbbbb. Only the lower 8-bits are used.

#### ALU Instructions

0x20: 100000aaaaabbbbb - ADD: Add contents of register bbbbb to register aaaaa, store result in register aaaaa
0x28: 101000aaaaaiiiii - ADD: Add immediate value in lower 5 bits of bbbbb to register aaaaa, store result in register aaaaa
0x21: 100001aaaaabbbbb - SUB: Subtract contents of register bbbbb from register aaaaa, store result in register aaaaa
0x29: 101001aaaaaiiiii - SUB: Subtract immediate value in lower 5 bits of bbbbb from register aaaaa, store result in register aaaaa
0x22: 100010aaaaabbbbb - AND: Bitwise AND contents of register bbbbb with register aaaaa, store result in register aaaaa
0x2A: 101010aaaaabbbbb - AND: Bitwise AND contents of immediate value in lower 5 bits of bbbbb with register aaaaa, store result in register aaaaa
0x23: 100011aaaaabbbbb - OR: Bitwise OR contents of register bbbbb with register aaaaa, store result in register aaaaa
0x24: 100100aaaaabbbbb - XOR: Bitwise XOR contents of register bbbbb with register aaaaa, store result in register aaaaa
0x25: 100101aaaaabbbbb - NOT: Bitwise NOT contents of register bbbbb, store result in register aaaaa
0x26: 100110aaaaabbbbb - SHL: Shift contents of register aaaaa left by number of bits specified in lower 5 bits of register bbbbb, store result in register aaaaa
0x2E: 101110aaaaaiiiii - SHL: Shift contents of register aaaaa left by immediate value in lower 5 bits of bbbbb, store result in register aaaaa
0x27: 100111aaaaabbbbb - SHR: Shift contents of register aaaaa right by number of bits specified in lower 5 bits of register bbbbb, store result in register aaaaa
0x2F: 101111aaaaaiiiii - SHR: Shift contents of register aaaaa right by immediate value in lower 5 bits of bbbbb, store result in register aaaaa
0x2B: 101010aaaaabbbbb - MUL: Multiply contents of register aaaaa by register bbbbb, store the upper 32 bits of the result in register aaaaa and the lower 32 bits in register bbbbb
0x2C: 101011aaaaabbbbb - DIV: Divide contents of register aaaaa by register bbbbb, store quotient in register aaaaa and the remainder in register bbbbb
0x2D: 101101aaaaabbbbb - MOV: Move contents of register bbbbb to register aaaaa

#### Control Flow Instructions

0x10: 010000aaaaabbbbb - BZ: Branch to address in register bbbbb if register aaaaa is zero
0x18: 011000aaaaaiiiii - BZ: Branch to PC + (immediate value * 2) if register aaaaa is zero. The immediate value is a signed 5-bit value specified by iiiii.
0x11: 010001aaaaabbbbb - BNZ: Branch to address in register bbbbb if register aaaaa is not zero
0x19: 011001aaaaaiiiii - BNZ: Branch to PC + (immediate value * 2) if register aaaaa is not zero. The immediate value is a signed 5-bit value specified by iiiii.
0x12: 010010aaaaabbbbb - BLT: Branch to address in register bbbbb if register aaaaa is less than zero (signed)
0x1A: 011010aaaaaiiiii - BLT: Branch to PC + (immediate value * 2) if register aaaaa is less than zero (signed). The immediate value is a signed 5-bit value specified by iiiii.
0x13: 010011aaaaabbbbb - BGT: Branch to address in register bbbbb if register aaaaa is greater than zero (signed)
0x1B: 011011aaaaaiiiii - BGT: Branch to PC + (immediate value * 2) if register aaaaa is greater than zero (signed). The immediate value is a signed 5-bit value specified by iiiii.
0x14: 010100aaaaabbbbb - BLE: Branch to address in register bbbbb if register aaaaa is less than or equal to zero (signed)
0x1C: 011100aaaaaiiiii - BLE: Branch to PC + (immediate value * 2) if register aaaaa is less than or equal to zero (signed). The immediate value is a signed 5-bit value specified by iiiii.
0x15: 010101aaaaabbbbb - BGE: Branch to address in register bbbbb if register aaaaa is greater than or equal to zero (signed)
0x1D: 011101aaaaaiiiii - BGE: Branch to PC + (immediate value * 2) if register aaaaa is greater than or equal to zero (signed). The immediate value is a signed 5-bit value specified by iiiii.
0x16: 01011000000bbbbb - JMP/RET: Unconditional jump to address in register bbbbb (also can be used for a subroutine return)
0x1E: 011110iiiiiiiiii - JMP: Unconditional jump to PC + (immediate value * 2). The immediate value is a signed 10-bit value specified by iiiiiiiiii.
0x17: 010111aaaaabbbbb - CALL: Jump to address in register bbbbb and link return address in register aaaaa
0x1F: 011111aaaaaiiiii - CALL: Jump to PC + (immediate value * 2) and link return address in register aaaaa. The immediate value is a signed 5-bit value specified by iiiii

### Exceptions and Interrupts
There are 32 architectural exceptions which are the first 32 interrupt vectors. These include:
0: Reset
1: Instruction Fault
2: Data Fault
3: Illegal Instruction
4: Divide by Zero
5: Invalid Interrupt
6: Invalid Syscall

The rest are reserved for future use.

There are 32 architectural interrupts starting at vector number 32. Each interrupt has a corresponding bit in the Interrupt Enable Register (IER).
When an interrupt is triggered, if its corresponding bit in the IER is set, the CPU will save the current PC to the Interrupt Link Register (ILR) and jump to the address specified in the Interrupt Vector Table (IVT).
The IVT base address is stored in the Interrupt Vector Base Register (IVBR), and each interrupt's handler address is located at an offset of 4 bytes from the base address (i.e., IVBR + (interrupt_number * 4)).

It is the responsibility of the interrupt handler to save and restore any registers it uses, as well as to clear the interrupt condition if necessary. Which register is the stack pointer is not defined by the architecture,
but must be agreed upon by user software and the operating system's interrupt handlers.

### Syscalls

Syscalls are similar to interrupts, but are triggered by the SYSCALL instruction. There are two SYSCALL instructions: one that takes an 10-bit immediate value and one that takes the syscall number from a register.
When a SYSCALL is executed, the CPU saves the current PC to the ILR and jumps to the address specified in the Syscall Vector Table (SVT)

It is the responsibility of the syscall handler to save and restore any registers it uses, as well has properly handle any ABI conventions for passing arguments and returning values.

### Machine Registers

There are 32 machine registers, M0-M31. These are accessed using the MOVM instruction.

#### Machine Register List
M0: Interrupt Enable Register (IER) - Controls the enabling/disabling of interrupts. Each bit corresponds to a specific interrupt line.
M1: Interrupt Vector Base Register (IVBR) - Holds the base address for the interrupt vector table.
M2: Interrupt Vector Limit Register (IVLR) - Holds the limit address for the interrupt vector table, defining the maximum valid address for interrupt vectors.
M3: Syscall Vector Base Register (SVBR) - Holds the base address for the syscall vector table.
M4: Syscall Vector Limit Register (SVLR) - Holds the limit address for the syscall vector table, defining the maximum valid address for syscall vectors. If a syscall is outside this range we
M5: Interrupt Link Register (ILR) - Used to store the return address when an interrupt is serviced.
M6: Fault Address Register (FAR) - Holds the address that caused a fault. The faulting instruction can be found in the ILR.
