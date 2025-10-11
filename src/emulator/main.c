#include "emulator.h"
#include "framebuffer.h"
#include "uart.h"
#include <stdio.h>
#include <stdlib.h>

int main(int argc, char **argv) {
  if (argc < 3) {
    fprintf(stderr, "Usage: %s '0x<offset>:<binary file|RAM>:<ro,rw> ...] \n",
            argv[0]);
    fprintf(stderr,
            "Example: %s 0x00000000:kernel.bin:rw 0x10000000:font.bin:rw\n",
            argv[0]);
    fprintf(stderr,
            "Special filename 'RAM' allocates RAM of the "
            "specified size instead of loading a file. It must be rw\n");
    fprintf(stderr, "You must specify at least one binary file to load\n");
    return 1;
  }
  size_t num_binaries = argc - 1;
  struct {
    u32 offset;
    const char *filename;
    bool read_only;
  } bin_list[num_binaries];
  // Parse the arguments
  for (int i = 0; i < num_binaries; i++) {
    char *arg = argv[i + 1];
    if (arg[0] != '0' || arg[1] != 'x') {
      fprintf(stderr, "Invalid argument (must start with 0x): %s\n", arg);
      return 1;
    }
    arg += 2;
    int offset = (int)strtol(arg, NULL, 16);
    char *filename = strchr(arg, ':');
    if (!filename) {
      fprintf(stderr, "Invalid argument, file specifier): %s\n", arg);
      return 1;
    }
    *filename = '\0';
    filename++;
    char *rw_ro_type = strchr(filename, ':');
    if (!rw_ro_type) {
      fprintf(stderr, "Invalid argument, missing ro/rw specifier: %s\n", arg);
      return 1;
    }
    *rw_ro_type = '\0';
    rw_ro_type++;
    bool read_only;
    if (strcmp(rw_ro_type, "ro") == 0) {
      read_only = true;
    } else if (strcmp(rw_ro_type, "rw") == 0) {
      read_only = false;
    } else {
      fprintf(stderr,
              "Invalid argument, ro/rw specifier must be 'ro' or 'rw': %s\n",
              arg);
      return 1;
    }
    bin_list[i].offset = offset;
    bin_list[i].filename = filename;
    bin_list[i].read_only = read_only;
  }
  emulator *emu = emulator_create();
  if (!emu) {
    fprintf(stderr, "Failed to create emulator instance\n");
    return 1;
  }
  // Add Framebuffer region
  framebuffer *fb = framebuffer_create(1920, 1080); // 1920x1080 framebuffer
  if (!fb) {
    fprintf(stderr, "Failed to create framebuffer\n");
    emulator_free(emu);
    return 1;
  }
  if (!framebuffer_install(fb, emu, 0x1000000)) {
    fprintf(stderr, "Failed to install framebuffer\n");
    framebuffer_free(fb);
    emulator_free(emu);
    return 1;
  }
  // Add UART region
  uart *u = uart_create(stdout);
  if (!u) {
    fprintf(stderr, "Failed to create UART instance\n");
    framebuffer_free(fb);
    emulator_free(emu);
    return 1;
  }
  if (!uart_install(u, emu, 0x100000)) {
    fprintf(stderr, "Failed to install UART\n");
    uart_free(u);
    framebuffer_free(fb);
    emulator_free(emu);
    return 1;
  }
  // Load the user specified binaries
  for (int i = 0; i < num_binaries; i++) {
    const char *filename = bin_list[i].filename;
    u32 offset = bin_list[i].offset;
    bool read_only = bin_list[i].read_only;
    if (strcmp(filename, "RAM") == 0) {
      if (read_only) {
        fprintf(stderr, "Error: Cannot allocate read-only RAM\n");
        framebuffer_free(fb);
        uart_free(u);
        emulator_free(emu);
        return 1;
      }
      // Allocate RAM of the specified size
      fprintf(stderr, "Allocating RAM of size 0x%X at offset 0x%X\n", offset,
              offset);
      if (!emulator_register_region(emu, "RAM", offset, 0x10000, // 64KB RAM
                                    (u8 *)malloc(0x10000), false, true)) {
        fprintf(stderr, "Failed to allocate RAM region\n");
        framebuffer_free(fb);
        uart_free(u);
        emulator_free(emu);
        return 1;
      }
    } else {
      fprintf(stderr, "Loading binary file '%s' at offset 0x%X (%s)\n",
              filename, offset, read_only ? "ro" : "rw");
      if (!emulator_load_binary(emu, filename, offset, read_only)) {
        fprintf(stderr, "Failed to load binary file: %s\n", filename);
        framebuffer_free(fb);
        uart_free(u);
        emulator_free(emu);
        return 1;
      }
    }
  }
  emulator_reset(emu);
  bool running = true;
  char last_line[256] = {0};
  while (running) {
    framebuffer_update(fb);
    emulator_machine_state state = {};
    emulator_get_state(emu, &state);
    emulator_machine_state_dump(&state, stderr);
    char *inst_prev = emulator_disassemble_at(emu, state.pc - 2, 2, NULL);
    char *inst_this = emulator_disassemble_at(emu, state.pc, 2, NULL);
    char *inst_next = emulator_disassemble_at(emu, state.pc + 2, 2, NULL);
    u16 prev_inst = emulator_read_mem_16(emu, state.pc - 2);
    u16 this_inst = emulator_read_mem_16(emu, state.pc);
    u16 next_inst = emulator_read_mem_16(emu, state.pc + 2);
    fprintf(stderr, "   0x%08X: 0x%04X %s", state.pc - 2, prev_inst,
            inst_prev ? inst_prev : "???");
    fprintf(stderr, "-> 0x%08X: 0x%04X %s", state.pc, this_inst,
            inst_this ? inst_this : "???");
    fprintf(stderr, "   0x%08X: 0x%04X %s", next_inst, state.pc + 2,
            inst_next ? inst_next : "???");
    for (;;) {
      fprintf(stderr, "> ");
      char line[256];
      if (!fgets(line, sizeof(line), stdin)) {
        running = false;
        break;
      }
      char *argv[16];
      int argc = 0;
      char *p = line;
      while (*p && argc < 16) {
        while (*p == ' ' || *p == '\t')
          p++;
        if (*p == '\0' || *p == '\n')
          break;
        argv[argc++] = p;
        while (*p && *p != ' ' && *p != '\t' && *p != '\n')
          p++;
        if (*p) {
          *p++ = '\0';
        }
      }
      if (argc == 0 || strcmp(argv[0], "c") == 0 ||
          strcmp(argv[0], "continue") == 0) {
        while (emulator_run(emu, 1000000) > 0) {
          // Do nothing, just keep stepping
          framebuffer_update(fb);
          SDL_Event event;
          if (SDL_PollEvent(&event)) {
            if (event.type == SDL_QUIT) {
              fprintf(stderr, "Exiting on window close\n");
              running = false;
              goto outer_break;
            }
          }
          if (emulator_breakpoint_hit(emu)) {
            emulator_clear_breakpoint(emu);
            goto outer_break;
          }
        }
      } else {
        if (strcmp(argv[0], "s") == 0 || strcmp(argv[0], "step") == 0) {
          // Step
          if (!emulator_step(emu)) {
            fprintf(stderr, "Emulator step failed\n");
            running = false;
          }
          break;
        } else if (strcmp(argv[0], "q") == 0 || strcmp(argv[0], "quit") == 0) {
          running = false;
        } else if (strcmp(argv[0], "r") == 0 || strcmp(argv[0], "run") == 0) {
          int num = 1000000;
          if (argc > 1) {
            num = atoi(argv[1]);
            if (num <= 0) {
              fprintf(stderr, "Invalid instruction count: %s\n", argv[1]);
              continue;
            }
          }
          int ret = emulator_run(emu, num);
          if (ret < 0) {
            fprintf(stderr, "Emulator run failed\n");
            running = false;
          } else if (ret == 0) {
            fprintf(stderr, "Emulator halted\n");
            running = false;
          } else {
            fprintf(stderr, "Emulator ran %d instructions\n", ret);
          }
          break;
        } else if (strcmp(argv[0], "m") == 0 || strcmp(argv[0], "mem") == 0) {
          if (argc < 2) {
            fprintf(stderr, "Usage: %s <address> [<count>]\n", argv[0]);
            continue;
          }
          u32 address = (u32)strtol(argv[1], NULL, 0);
          address &= ~0xF; // Align to 16 bytes
          int count = 64;  // Default to 64 bytes
          if (argc > 2) {
            count = atoi(argv[2]);
            if (count <= 0 || count > 256) {
              fprintf(stderr, "Invalid count: %s\n", argv[2]);
              continue;
            }
          }
          u32 end_address = address + count;
          end_address = (end_address + 0xF) & ~0xF; // Align to 16 bytes
          for (int i = 0; i < count; i += 16) {
            for (int j = 0; j < 16; j += 4) {
              u32 addr = address + i + j;
              if (addr >= end_address) {
                break;
              }
              u32 value = emulator_read_mem_32(emu, addr);
              if (j == 0) {
                fprintf(stderr, "0x%08X: %08X", addr, value);
              } else {
                fprintf(stderr, " %08X", value);
              }
            }
            fprintf(stderr, "\n");
          }
        } else {
          fprintf(stderr, "Unknown command: %s\n", argv[0]);
        }
        strcpy(last_line, line);
      }
    }
  outer_break:
    free(inst_prev);
    free(inst_this);
    free(inst_next);
  }
  emulator_free(emu);
  framebuffer_free(fb);
  uart_free(u);
  return 0;
}
