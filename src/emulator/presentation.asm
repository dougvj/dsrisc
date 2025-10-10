ivt:
  .long reset
.align 256 ; Reserve 256 bytes for the IVT
xy_cmd:
  .string "XY", 0
text_cmd:
  .string "TEXT", 0
pallete_cmd:
  .string "PALLETE", 0
image_row_cmd:
  .string "IMAGEROW", 0
image_rle_cmd:
  .string "IMAGERLE", 0
clear_cmd:
  .string "CLEAR", 0
pause_cmd:
  .string "PAUSE", 0
.align 4
cmd_strings:
  .long 0
  .long xy_cmd
  .long text_cmd
  .long pallete_cmd
  .long image_row_cmd
  .long image_rle_cmd
  .long clear_cmd
  .long pause_cmd
cmd_calls:
  .long 0
  .long xy_cmd_call
  .long text_cmd_call
  .long pallete_cmd_call
  .long image_row_cmd_call
  .long image_rle_cmd_call
  .long clear_cmd_call
  .long pause_cmd_call
.align 4
.literal_table 0x18

.align 2
process_presentation_end:
  mov r0, r0
  jmp process_presentation_end
reset:
  ld r5, syscall_table
  movm m3, r5 ; m3 is the syscall table pointer
  ; Load the sp
  ld sp, 0x20008000
process_presentation:
  ld r16, 0x30000000; Base address of the command list
  ld r0, 0x00000011 ; Clear r0 (used for clearing screen)
  ;mov r0, r0
  ld r5, clear_screen
  call [r5] ; Clear the screen
  process_presentation_loop:
  ld.w r15, [r16] ; Load the command
  bz r15, process_presentation_end ; If null terminator, we're done
  ld r0, cmd_strings
  mov r1, r15
  shl r1, 2 ; Each entry is 4 bytes
  add r0, r1 ; Get the address entry
  ld r0, [r0] ; Load the command string address
  ; mov r0, r0
  ld r3, 0x0000FF22 ; Nice green color for text
  push r1
  push r2
  ld r1, 1000 ; y position
  ld r2, 10 ;x position
  ;ld r5, write_string_fb
  ;call [r5] ; Write the command to the framebuffer for debugging
  pop r2
  pop r1
  ld r0, cmd_calls
  add r0, r1 ; Get the call entry
  ld r0, [r0] ; Load the command function address
  ; mov r0, r0
  call [r0] ; Call the command function
  add r16, 2
  ld.w r17, [r16] ; Load the next command offset
  add r16, 2
  add r16, r17
  mov r17, r16
  and r17, 3
  bz r17, skip_align
  ld r17, 3
  or r16, r17
  add r16, 1
skip_align:
  jmp process_presentation_loop

.align 4
.literal_table 0x4

xy_cmd_call:
  push r16
  add r16, 4 ; Move to x
  ld.w r23, [r16]
  add r16, 2;
  ld.w r24, [r16] ; Load y
  pop r16
  ret

text_cmd_call:
  push r16
  push r5
  push lr
  add r16, 4 ; move to string data
  mov r0, r16 ; r0 = pointer to string
  mov r1, r24 ;
  mov r2, r23 ;
  ld r3, 0x0000FF22 ; Nice green color for text
  ld r5, write_string_fb
  call [r5] ; Write the string to the framebuffer
  pop lr
  pop r5
  pop r16
  ret

pallete_cmd_call:
  ; mov r0, r0
  push r16
  add r16, 4 ; Move to pallete data
  mov r25, r16 ; r25 = pointer to pallete data
  pop r16
  ; mov r0, r0
  ret

image_row_cmd_call:
  push r16
  push r5
  push r0
  push r1
  push r2
  push r3
  push r4
  push lr
  add r16, 2 ; move to image data size
  ld.w r0, [r16] ; r0 = image data size
  add r16, 2 ; move to image data
  mov r1, r23 ; r1 = x
  mov r2, r24 ; r2 = y
  ld r4, 1920 ; Screen width in pixels
  shl r4, 2 ; r4 = screen_width * 4 (4 bytes per pixel)
  mul r2, r4 ; r4 = y * screen_width * 4
  shl r1, 2 ;
  add r4, r1 ; r4 = y * screen_width * 4 + x * 4
  add r4, r20 ; Add framebuffer base address
  ld r5, 0
write_pixel:
  mov r3 , r25 ; r3 = pallete pointer
  sub r0, 1
  ld.b r5, [r16] ; Load the pixel index
  shl r5, 2 ; r1 = pixel index * 4 (4 bytes per color)
  add r3, r5
  ld r3, [r3] ; Load the color from the pallete
  st r3, [r4] ; Write the pixel to the framebuffer
  add r16, 1 ; Move to the next pixel index
  add r4, 4 ; Move to the next pixel (4 bytes)
  bnz r0, write_pixel
  ; Assume auto y increment for next row
  add r24, 1
  pop lr
  pop r4
  pop r3
  pop r2
  pop r1
  pop r0
  pop r5
  pop r16
  ret

.literal_table 0x8

pause_cmd_call:
  push r0
  ld r0, 0x40000
pause_loop:
  sub r0, 1
  bnz r0, pause_loop
  pop r0
  mov r0, r0
  ret

image_rle_cmd_call:
  push r16
  push r5
  push r0
  push r1
  push r2
  push r3
  push r4
  push lr
  add r16, 2 ; move to image data size
  ld.w r0, [r16] ; r0 = image data size
  add r16, 2 ; move to image data
  mov r1, r23 ; r1 = x
  mov r2, r24 ; r2 = y
  ld r4, 1920 ; Screen width in pixels
  shl r4, 2 ; r4 = screen_width * 4 (4 bytes per pixel)
  mul r2, r4 ; r4 = y * screen_width * 4
  shl r1, 2 ;
  add r4, r1 ; r4 = y * screen_width * 4 + x * 4
  add r4, r20 ; Add framebuffer base address
  ld r5, 0
write_pixel_rle:
  sub r0, 2
  ld.b r5, [r16] ; Load the pixel count
  add r16, 1 ; Move to the pixel index
  ld.b r1, [r16] ; Load the pixel index
  shl r1, 2 ; r1 = pixel index * 4 (4 bytes per color)
  mov r3 , r25 ; r3 = pallete pointer
  add r3, r1
write_pixel_loop:
  ; mov r0, r0
  ld r2, [r3] ; Load the color from the pallete
  st r2, [r4] ; Write the pixel to the framebuffer
  add r4, 4 ; Move to the next pixel (4 bytes)
  sub r5, 1
  bnz r5, write_pixel_loop
  add r16, 1 ; Move to the next pixel index
  bnz r0, write_pixel_rle
  ; mov r0, r0
  ; Assume auto y increment for next row
  add r24, 1
  pop lr
  pop r4
  pop r3
  pop r2
  pop r1
  pop r0
  pop r5
  pop r16
  ret

clear_cmd_call:
  push r0
  push r5
  push lr
  ld r0, 0x00000011 ; Clear color
  ld r5, clear_screen
  call [r5] ; Clear the screen
  pop lr
  pop r5
  pop r0
  ret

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
.literal_table 0x10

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
  mov r3, r20 ; fb base address for address calculation
  mov r5, r20
  add r5, r21 ; end address
clear_screen_loop:
  st r0, [r3]
  add r3, 4 ; Move to the next pixel (4 bytes)
  mov r6, r3
  sub r6, r5
  bnz r6, clear_screen_loop ; Loop until the end of the framebuffer
  pop lr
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
.literal_table 0x28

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
