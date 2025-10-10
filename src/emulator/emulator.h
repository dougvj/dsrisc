#pragma once
#include "types.h"
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>

typedef struct emulator emulator;
emulator *emulator_create();
void emulator_free(emulator *emu);
int emulator_run(emulator *emu, u32 icount);

typedef bool (*emu_read_handler)(emulator *emu, u32 address, u32 *value,
                                 void *context);
typedef bool (*emu_write_handler)(emulator *emu, u32 address, u32 value,
                                  void *context);

static int emulator_step(emulator *emu) { return emulator_run(emu, 1); }

typedef struct emulator_machine_state {
  u32 registers[32]; // General purpose registers
  u32 machine[32];   // Machine registers
  u32 pc;            // Program counter
} emulator_machine_state;

void emulator_reset(emulator *emu);

bool emulator_register_region_handler(emulator *emu, const char *region_name,
                                      u32 start, u32 size,
                                      emu_read_handler read_handler,
                                      emu_write_handler write_handler,
                                      void *context, void (*on_free)(void *));

bool emulator_register_region(emulator *emu, const char *region_name, u32 start,
                              u32 size, u8 *data, bool read_only, bool free_on_free);

 bool emulator_load_binary(emulator *emu, const char *filename,
                                 u32 load_address, bool read_only);

u8 emulator_read_mem_8(emulator *emu, u32 address);
u16 emulator_read_mem_16(emulator *emu, u32 address);
u32 emulator_read_mem_32(emulator *emu, u32 address);
bool emulator_get_state(emulator *emu, emulator_machine_state *state);
void emulator_machine_state_dump(emulator_machine_state *state, FILE *out);
void emulator_free_state(emulator_machine_state *state);
char* emulator_disassemble_at(emulator *emu, u32 address, size_t count_bytes,
                              size_t* output_size);
bool emulator_breakpoint_hit(emulator *emu);
void emulator_clear_breakpoint(emulator *emu);
void emulator_trigger_interrupt(emulator *emu, u32 vector);
