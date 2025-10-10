ivt:
  .long reset
.align 256 ; Reserve 256 bytes for the IVT
.literal_table 0x14
hello_string:
  .string "Hello, World!", 0
.align 4
pointer_test:
  .long 0xDEADBEEF
.align 2
reset:
  ld r0, pointer_test ; Should be the address of pointer_test
  ld r1, [pointer_test] ; Should be 0xDEADBEEF
  ; Load the syscall table address
  ld r5, syscall_table
  movm m3, r5 ; m3 is the syscall table pointer
  ; Load the sp
  ld sp, 0x20008000
loop:
  ;ld r0, hello_string
  ; Write string is too far away, load the address
  ;ld r1, write_string_uart
  ; call [r1]
  ld r0, 0; color start
  call test_pattern
  ld r0, 0x00000000; color black
  ld r1, clear_screen
  call [r1]
  ld r0, hello_string
  ld r1, 100 ; x position
  ld r2, 100 ; y position
  ld r3, 0x00FF33 ; Nice green color
  ld r4, write_string_fb
  mov r0, r0
  call [r4]
  mov r0, r0 ; Magic break
  jmp loop

.align 4
.literal_table 0x4

test_pattern:
  push r0
  push r3
  push r5
  push r6
  push r20
  push r21
  push lr
  ld r3, load_fb_base_address
  call [r3]
  pop lr
  mov r3, r20 ; fb base address for address calculation
  mov r5, r20
  add r5, r21 ; end address
test_pattern_loop:
  st r0, [r3]
  add r3, 4 ; Move to the next pixel (4 bytes)
  mov r6, r3
  sub r6, r5
  ; Draw pixel
  add r0, 8
  bnz r6, test_pattern_loop ; Loop until the end of the framebuffer
  pop r21
  pop r20
  pop r6
  pop r5
  pop r3
  pop r0
  ret

.align 4
.literal_table 0x8

load_fb_base_address:
  ld r20, 0x1000000 ; fb base address
  ld r21, 8294400; The framebuffer size (1920*1080*4)
  ret

clear_screen:
  push r3
  push r5
  push r6
  push lr
  call load_fb_base_address
  pop lr
  mov r3, r20 ; fb base address for address calculation
  mov r5, r20
  add r5, r21 ; end address
clear_screen_loop:
  st r0, [r3]
  add r3, 4 ; Move to the next pixel (4 bytes)
  mov r6, r3
  sub r6, r5
  bnz r6, clear_screen_loop ; Loop until the end of the framebuffer
  pop r6
  pop r5
  pop r3
  ret

write_string_uart:
  push r0
  push r1
  push r2
  ld r2, 0x100000; Base address of the 'UART'
write_string_loop:
  ld.b r1, [r0]
  bz r1, write_string_end
  st.b r1, [r2] ; Write to UART
  add r0, 1
  jmp write_string_loop
write_string_end:
  pop r2
  pop r1
  pop r0
  ret

.align 4
.literal_table 0x18

write_string_fb:
  push r0
  push r1
  push r3
  push r20
  push r21
  push lr
  ld r7, load_fb_base_address
  call [r7]
  ld r7, 0x10000000; Font base address
  ld r4, 1920 ; Screen width in pixels
  mul r1, r4 ; r4 = y * screen_width
  add r4, r2 ; r4 = y * screen_width + x
  shl r4, 2 ; r4 = (y * screen_width + x) * 4 (4 bytes per pixel)
  add r4, r20 ; Add framebuffer base address
  mov r5, r4; Save original offset left
  mov r11, r4; Save original offset top
  ld r12, 16; 16 rows
write_char_loop:
  ld.b r2, [r0] ; Load the character
  ld r13, write_string_fb_done
  bz r2, [r13] ; If null terminator, we're done
  shl r2, 4; Each character is 16 bytes, so multiply by 16 (shift left by 4)
  add r7, r2 ; r3 now points to the character data
write_char_row_loop:
  ld.b r8, [r7] ; Load the byte for the current row
  ld r6, 7 ; 8 rows per character, but we count from 7 to 0
write_char_pixel_loop:
  mov r9, r8
  shr r9, r6
  and r9, 1 ; Isolate the bit for the current pixel
  sub r9, 1 ; If the previous bit was set, r9 will be 0, else FFFFFFFF
  not r9, r9 ; Invert it, so now 0 means black pixel, FFFFFFFF means white pixel
  and r9, r3 ; Mask with the color in r3
  st r9, [r4]
  add r4, 4
  st r9, [r4] ; Duplicate pixel for 2x width
  add r4, 4 ; We leave the next row blank for a scanline effect
  sub r6, 1
  bge r6, write_char_pixel_loop ; Loop for all 8 pixels in the row
  add r7, 1 ; Move to the next byte (next row of the character)
  sub r12, 1 ; One less row to draw
  bz r12, char_done
  mov r4, r11 ; Reset r4 to the start of the character position
  ld r8, 15360 ; 1920 * 8
  add r4, r8 ; Move down one row (1920 * 8)
  mov r11, r4; Save original offset
  jmp write_char_row_loop
char_done:
  sub r7, r2 ; Restore r3 to font base address
  sub r7, 16; ; Move back to the start of the character data
  add r0, 1 ; Move to the next character
  ld r4, 64 ; 8 pixels wide + 8 pixels space
  add r5, r4 ; Move right for the next character (8 pixels wide)
  mov r4, r5 ; Update r4 to the new character position
  mov r11, r4; Update r11 to the new character position
  ld r12, 16; Reset row count
  jmp write_char_loop
write_string_fb_done:
  pop lr
  pop r21
  pop r20
  pop r3
  pop r2
  pop r0
  ret


syscall_0:
  push r0
  add r0, 1
  pop r0
  reti
.align 4
.literal_table 0x10
.align 4
syscall_table:
  .long syscall_0
