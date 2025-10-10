#include "emulator.h"
#include "assembler.h"
#include <assert.h>
#include <inttypes.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef struct memory_region {
  char *region_name;
  u32 start;
  u32 end;
  u32 mask;
  emu_read_handler read_handler;
  emu_write_handler write_handler;
  void (*on_free)(void *context);
  void *context;
} memory_region;

typedef struct emulator {
  u32 r[32]; // General purpose registers
  u32 pc;    // Program counter
  u32 m[32]; // Machine registers
  memory_region *regions;
  size_t region_capacity;
  size_t region_count;
  memory_region *region_data_cache;
  memory_region *region_instruction_cache;
  bool breakpoint_hit;
} emulator;

emulator *emulator_create() {
  emulator *emu = (emulator *)malloc(sizeof(emulator));
  if (!emu) {
    return NULL;
  }
  memset(emu, 0, sizeof(emulator));
  return emu;
}

void emulator_free(emulator *emu) {
  if (!emu) {
    return;
  }
  for (int i = 0; i < emu->region_count; i++) {
    free(emu->regions[i].region_name);
    if (emu->regions[i].on_free) {
      emu->regions[i].on_free(emu->regions[i].context);
    }
  }
  free(emu->regions);
  free(emu);
}

static void do_double_fault(emulator *emu) {
  fprintf(stderr, "Double fault at PC=0x%08X\n", emu->pc);
  exit(1);
}

static void do_interrupt(emulator *emu, u32 vector) {
  u32 ivt_address = emu->m[1];
  if (ivt_address & 3) {
    fprintf(stderr, "Unaligned IVT address: 0x%08X\n", ivt_address);
    do_double_fault(emu);
    return;
  }
  u32 handler_address = emulator_read_mem_32(emu, ivt_address + vector * 4);
  fprintf(stderr,
          "Interrupt: %u Handler 0x%08X at PC=0x%08X (from ivt 0x%08X)\n",
          vector, handler_address, emu->pc, ivt_address);
  emu->m[5] = emu->pc; // Interrupt link register
  emu->pc = handler_address;
}

static void do_instruction_fault(emulator *emu) {
  do_interrupt(emu, 0x1); // Instruction fault
}

static void do_syscall(emulator *emu, u32 syscall_number) {
  u32 svt_address = emu->m[3];
  if (svt_address & 3) {
    fprintf(stderr, "Unaligned SVT address: 0x%08X\n", svt_address);
    do_instruction_fault(emu);
    return;
  }
  u32 handler_address =
      emulator_read_mem_32(emu, svt_address + syscall_number * 4);
  fprintf(stderr, "Syscall: %u Handler 0x%08X at PC=0x%08X (from svt 0x%08X)\n",
          syscall_number, handler_address, emu->pc, svt_address);
  emu->m[5] = emu->pc + 2; // Interrupt link register
  emu->pc = handler_address;
}

static void do_bus_error(emulator *emu, bool data, u32 address) {
  fprintf(stderr, "Bus error on %s access at PC=0x%08X\n",
          data ? "data" : "instruction", emu->pc);
  emu->m[6] = address; // Fault address register
  do_interrupt(emu,
               data ? 0x2 : 0x1); // Data bus error or instruction bus error
}

static void do_illegal_instruction(emulator *emu, u16 instruction) {
  fprintf(stderr, "Illegal instruction: 0x%04X at PC=0x%08X\n", instruction,
          emu->pc);
  // For now, just quit
  exit(1);
  do_interrupt(emu, 0x3); // Illegal instruction
}

static int run_instruction(emulator *emu);

int emulator_run(emulator *emu, u32 icount) {
  int cycle_count = 0;
  for (u32 i = 0; i < icount; i++) {
    cycle_count += run_instruction(emu);
    if (emu->breakpoint_hit) {
      fprintf(stderr, "Breakpoint hit at PC=0x%08X\n", emu->pc);
      break;
    }
  }
  return cycle_count;
}

bool emulator_breakpoint_hit(emulator *emu) { return emu->breakpoint_hit; }

void emulator_clear_breakpoint(emulator *emu) {
  if (emu) {
    emu->breakpoint_hit = false;
  }
}

void emulator_reset(emulator *emu) {
  if (!emu) {
    return;
  }
  for (int i = 0; i < 32; i++) {
    emu->r[i] = 0;
  }
  emu->pc = emulator_read_mem_32(emu, 0x0);
}

bool emulator_register_region_handler(emulator *emu, const char *region_name,
                                      u32 start, u32 size,
                                      emu_read_handler read_handler,
                                      emu_write_handler write_handler,
                                      void *context, void (*on_free)(void *)) {
  // Get the size aligned to power of 2
  if (size > 0x80000000) {
    fprintf(stderr, "Memory region '%s' size 0x%08X is too large\n",
            region_name, size);
    return false;
  }
  u32 aligned_size = 1;
  while (aligned_size < size) {
    aligned_size <<= 1;
  }
  u32 mask = ~(aligned_size - 1);
  // Make sure the start is aligned to the aligned size
  if ((start & (aligned_size - 1)) != 0) {
    fprintf(stderr,
            "Memory region '%s' start address 0x%08X is not aligned to size "
            "0x%08X\n",
            region_name, start, aligned_size);
    return false;
  }

  if (emu->region_count >= emu->region_capacity) {
    size_t new_capacity =
        emu->region_capacity == 0 ? 4 : emu->region_capacity * 2;
    memory_region *new_regions = (memory_region *)realloc(
        emu->regions, new_capacity * sizeof(memory_region));
    if (!new_regions) {
      fprintf(stderr, "Failed to allocate memory for memory regions\n");
      return false;
    }
    emu->regions = new_regions;
    emu->region_capacity = new_capacity;
  }
  // Insert new region in sorted order
  int i = 0;
  size_t end = start + ~mask;
  for (i = 0; i < emu->region_count; i++) {
    memory_region *region = &emu->regions[i];
    size_t region_end = region->start + region->mask;
    if (region->start > start) {
      break;
    }
  }
  size_t insert_index = i;
  fprintf(stderr, "Inserting region '%s' at index %d\n", region_name,
          insert_index);
  // CHeck that we don't overlap with the adjacent regions
  if (i > 0) {
    memory_region *prev = &emu->regions[i - 1];
    size_t prev_end = prev->start + ~prev->mask;
    if (start <= prev_end) {
      fprintf(stderr,
              "Memory region '%s' (0x%08X - 0x%08X) overlaps with existing "
              "region '%s' (0x%08X - 0x%08X)\n",
              region_name, start, end, prev->region_name, prev->start,
              prev_end);
      return false;
    }
  }
  if (i < emu->region_count) {
    memory_region *next = &emu->regions[i];
    if (end >= next->start) {
      fprintf(stderr,
              "Memory region '%s' (0x%08X - 0x%08X) overlaps with existing "
              "region '%s' (0x%08X - 0x%08X)\n",
              region_name, start, end, next->region_name, next->start,
              next->start + ~next->mask);
      return false;
    }
  }
  for (size_t i = emu->region_count; i > insert_index; i--) {
    emu->regions[i] = emu->regions[i - 1];
  }
  memory_region *new_region = &emu->regions[insert_index];
  new_region->region_name = strdup(region_name);
  new_region->start = start;
  new_region->end = start + size - 1;
  new_region->mask = mask;
  new_region->read_handler = read_handler;
  new_region->write_handler = write_handler;
  new_region->context = context;
  new_region->on_free = on_free;
  emu->region_count++;
  return true;
}

static bool _region_read_direct(emulator *emu, u32 address, u32 *value,
                                void *context) {
  u32 *data = (u32 *)context;
  assert((address & 3) == 0); // must be aligned
  *value = data[address >> 2];
  return true;
}

static bool _region_write_direct(emulator *emu, u32 address, u32 value,
                                 void *context) {
  u32 *data = (u32 *)context;
  assert((address & 3) == 0); // must be aligned
  data[address >> 2] = value;
  return true;
}

static bool _region_write_nop(emulator *emu, u32 address, u32 value,
                              void *context) {
  return false; // bus error
}

bool emulator_register_region(emulator *emu, const char *region_name, u32 start,
                              u32 size, u8 *data, bool read_only, bool free_on_free) {
  emu_read_handler read_handler = _region_read_direct;
  emu_write_handler write_handler =
      read_only ? _region_write_nop : _region_write_direct;
  return emulator_register_region_handler(emu, region_name, start, size,
                                          read_handler, write_handler, data,
                                          free_on_free ? free : NULL);
}

bool emulator_load_binary(emulator *emu, const char *filename,
                          u32 load_address, bool read_only) {
  FILE *file = fopen(filename, "rb");
  if (!file) {
    return false;
  }
  fseek(file, 0, SEEK_END);
  long file_size = ftell(file);
  fseek(file, 0, SEEK_SET);
  if (file_size <= 0) {
    fclose(file);
    return false;
  }
  // Align the size to power of 2
  u32 aligned = file_size;
  u32 aligned_size = 1;
  while (aligned_size < aligned) {
    aligned_size <<= 1;
  }
  u8 *data = (u8 *)malloc(aligned_size);
  memset(data, 0, aligned_size);
  if (!data) {
    fclose(file);
    return false;
  }
  size_t read_size = fread(data, 1, file_size, file);
  fclose(file);
  if (read_size != file_size) {
    free(data);
    return false;
  }
  const char *base_filename = strrchr(filename, '/');
  if (!base_filename) {
    base_filename = filename;
  } else {
    base_filename++; // Skip the '/'
  }
  if (!emulator_register_region(emu, base_filename, load_address, aligned_size,
                                data, true, true)) {
    free(data);
    return false;
  }
  return true;
}

static void dump_regions(emulator *emu) {
  fprintf(stderr, "Num regions: %zu\n", emu->region_count);
  for (int i = 0; i < emu->region_count; i++) {
    fprintf(stderr, "Region %d: '%s' 0x%08X - 0x%08X (mask 0x%08X)\n", i,
            emu->regions[i].region_name, emu->regions[i].start,
            emu->regions[i].end, emu->regions[i].mask);
  }
}

// Always invoked with a cache miss
static memory_region *_find_region(emulator *emu, u32 address) {
  // Binary search
  size_t left = 0;
  size_t right = emu->region_count;
  while (left < right) {
    size_t mid = (left + right) / 2;
    memory_region *region = &emu->regions[mid];
    // fprintf(stderr, "Checking region '%s' for address 0x%08X\n",
    //         region->region_name, address);
    if ((address & region->mask) == region->start) {
      // fprintf(stderr,
      //        "Region cache miss, found region '%s' for address 0x%08X\n",
      //        region->region_name, address);
      return region;
    } else if (address < region->start) {
      right = mid;
    } else {
      left = mid + 1;
    }
  }
  fprintf(stderr, "No memory region found for address 0x%08X\n", address);
  return NULL;
}

memory_region *_find_region_cached(emulator *emu, u32 address,
                                   memory_region **cached) {
  memory_region *region = cached ? *cached : NULL;
  if (region) {
    if ((address & region->mask) != region->start) {
      region = NULL;
    }
  }
  if (!region) {
    region = _find_region(emu, address);
  }
  return region;
}

static u32 _emulator_read_mem_32(emulator *emu, u32 address,
                                 memory_region **cached) {
  memory_region *region = _find_region_cached(emu, address, cached);
  u32 value = 0;
  if (region && region->read_handler(emu, address & ~region->mask, &value,
                                     region->context)) {
    if (cached) {
      *cached = region;
    }
    return value;
  } else {
    // TODO data/instruction
    do_bus_error(emu, true, address);
    return 0xFFFFFFFF; // Never reached
  }
}

static void _emulator_write_mem_32(emulator *emu, u32 address, u32 value,
                                   memory_region **cached) {
  memory_region *region = _find_region_cached(emu, address, cached);
  if (region && region->write_handler(emu, address & ~region->mask, value,
                                      region->context)) {
    if (cached) {
      *cached = region;
    }
  } else {
    // TODO data/instruction
    do_bus_error(emu, true, address);
  }
}

// For now do read modify write operations on smaller sizes

void emulator_write_mem_32(emulator *emu, u32 address, u32 value) {
  memory_region **cached = &emu->region_data_cache;
  _emulator_write_mem_32(emu, address, value, cached);
}

void emulator_write_mem_16(emulator *emu, u32 address, u16 value) {
  memory_region **cached = &emu->region_data_cache;
  u32 aligned_address = address & ~3;
  u32 current_value = _emulator_read_mem_32(emu, aligned_address, cached);
  u32 shift = (address & 3) * 8;
  u32 mask = 0xFFFF << shift;
  u32 new_value = (current_value & ~mask) | ((value << shift) & mask);
  _emulator_write_mem_32(emu, aligned_address, new_value, cached);
}

void emulator_write_mem_8(emulator *emu, u32 address, u8 value) {
  memory_region **cached = &emu->region_data_cache;
  u32 aligned_address = address & ~3;
  u32 current_value = _emulator_read_mem_32(emu, aligned_address, cached);
  u32 shift = (address & 3) * 8;
  u32 mask = 0xFF << shift;
  u32 new_value = (current_value & ~mask) | ((value << shift) & mask);
  _emulator_write_mem_32(emu, aligned_address, new_value, cached);
}

u8 emulator_read_mem_8(emulator *emu, u32 address) {
  memory_region **cached = &emu->region_data_cache;
  u32 aligned_address = address & ~3;
  u32 value = _emulator_read_mem_32(emu, aligned_address, cached);
  return (value >> ((address & 3) * 8)) & 0xFF;
}

u16 emulator_read_mem_16(emulator *emu, u32 address) {
  memory_region **cached = &emu->region_data_cache;
  u32 aligned_address = address & ~3;
  u32 value = _emulator_read_mem_32(emu, aligned_address, cached);
  return (value >> ((address & 3) * 8)) & 0xFFFF;
}

u32 emulator_read_mem_32(emulator *emu, u32 address) {
  memory_region **cached = &emu->region_data_cache;
  u32 aligned_address = address & ~3;
  return _emulator_read_mem_32(emu, aligned_address, cached);
}

u32 emulator_read_instruction_32(emulator *emu, u32 address) {
  memory_region **cached = &emu->region_instruction_cache;
  u32 aligned_address = address & ~3;
  return _emulator_read_mem_32(emu, aligned_address, cached);
}

u16 emulator_read_instruction_16(emulator *emu, u32 address) {
  memory_region **cached = &emu->region_instruction_cache;
  u32 aligned_address = address & ~3;
  u32 value = _emulator_read_mem_32(emu, aligned_address, cached);
  return (value >> ((address & 3) * 8)) & 0xFFFF;
}

// Probably never necessary, but

bool emulator_get_state(emulator *emu, emulator_machine_state *state) {
  for (int i = 0; i < 32; i++) {
    state->registers[i] = emu->r[i];
  }
  state->pc = emu->pc;
  return true;
}

void emulator_machine_state_dump(emulator_machine_state *state, FILE *out) {
  if (!state || !out) {
    return;
  }
  fprintf(out, "PC: 0x%08X\n", state->pc);
  for (int i = 0; i < 32; i++) {
    fprintf(out, "R%02d: 0x%08X", i, state->registers[i]);
    if ((i + 1) % 4 == 0) {
      fprintf(out, "\n");
    } else {
      fprintf(out, "   ");
    }
  }
}

void emulator_free_state(emulator_machine_state *state) {
  if (state) {
    free(state);
  }
}

char *emulator_disassemble_at(emulator *emu, u32 address, size_t count_bytes,
                              size_t *output_size) {
  size_t input_buf_size;
  char *input_buf;
  FILE *input_stream = open_memstream(&input_buf, &input_buf_size);
  if (!input_stream) {
    return NULL;
  }
  for (size_t i = 0; i < count_bytes; i += 2) {
    u16 instruction = emulator_read_instruction_16(emu, address + i);
    fwrite(&instruction, sizeof(instruction), 1, input_stream);
  }
  char *output_buf;
  size_t output_size2;
  FILE *output_stream = open_memstream(&output_buf, &output_size2);
  if (!output_stream) {
    fclose(input_stream);
    free(input_buf);
    return NULL;
  }
  as_assembler *as = as_assembler_create();
  as_assembler_disassemble2(as, input_stream, output_stream);
  // Make sure it's null-terminated
  fwrite("\0", 1, 1, output_stream);
  fclose(input_stream);
  fclose(output_stream);
  free(input_buf);
  if (output_size) {
    *output_size = output_size2;
  }
  as_assembler_free(as);
  return output_buf;
}

static u32 sign_extend(u32 value, int bits) {
  u32 bit_test = 1 << (bits - 1);
  if (value & bit_test) {
    // Negative number
    u32 extend_mask = ~(bit_test - 1);
    return value | extend_mask;
  } else {
    return value;
  }
}

#define constructor __attribute__((constructor))

typedef void (*instruction_handler)(emulator *emu, u16 instruction);

static instruction_handler jump_table[64] = {0};
static const char *jump_table_names[64] = {0};

#define INSTRUCTION(name, opcode)                                              \
  static void instruction_##name(emulator *emu, u16 instruction);              \
  constructor static void register_instruction_##name() {                      \
    jump_table[opcode] = instruction_##name;                                   \
    jump_table_names[opcode] = #name;                                          \
  }                                                                            \
  static void instruction_##name(emulator *emu, u16 instruction)

#define op1(instruction) ((instruction >> 5) & 0x1F)
#define op2(instruction) (instruction & 0x1F)

INSTRUCTION(ill, 0x00) { do_illegal_instruction(emu, instruction); }

INSTRUCTION(reti, 0x01) {
  emu->pc = emu->m[5]; // Interrupt link register
}

INSTRUCTION(ld_reg, 0x02) {
  u32 dst = op1(instruction);
  u32 src = op2(instruction);
  u32 address = emu->r[src];
  emu->r[dst] = emulator_read_mem_32(emu, address);
  emu->pc += 2;
}

INSTRUCTION(ld_w, 0x04) {
  u32 dst = op1(instruction);
  u32 src = op2(instruction);
  u32 address = emu->r[src];
  emu->r[dst] = emulator_read_mem_16(emu, address);
  emu->pc += 2;
}

INSTRUCTION(ld_b, 0x06) {
  u32 dst = op1(instruction);
  u32 src = op2(instruction);
  u32 address = emu->r[src];
  emu->r[dst] = emulator_read_mem_8(emu, address);
  emu->pc += 2;
}

INSTRUCTION(ls_sw, 0x08) {
  u32 dst = op1(instruction);
  u32 src = op2(instruction);
  u32 address = emu->r[src];
  u32 data = emulator_read_mem_16(emu, address);
  data = sign_extend(data, 16);
  emu->r[dst] = data;
  emu->pc += 2;
}

INSTRUCTION(ld_sb, 0x09) {
  u32 dst = op1(instruction);
  u32 src = op2(instruction);
  u32 address = emu->r[src];
  u32 data = emulator_read_mem_8(emu, address);
  data = sign_extend(data, 8);
  emu->r[dst] = data;
  emu->pc += 2;
}

INSTRUCTION(st_reg, 0x03) {
  u32 src = op1(instruction);
  u32 dst = op2(instruction);
  u32 address = emu->r[dst];
  u32 value = emu->r[src];
  emulator_write_mem_32(emu, address, value);
  emu->pc += 2;
}

INSTRUCTION(st_w, 0x05) {
  u32 src = op1(instruction);
  u32 dst = op2(instruction);
  u32 address = emu->r[dst];
  u32 value = emu->r[src] & 0xFFFF;
  emulator_write_mem_16(emu, address, value);
  emu->pc += 2;
}

INSTRUCTION(st_b, 0x07) {
  u32 src = op1(instruction);
  u32 dst = op2(instruction);
  u32 address = emu->r[dst];
  u32 value = emu->r[src] & 0xFF;
  emulator_write_mem_8(emu, address, value);
  emu->pc += 2;
}

INSTRUCTION(push, 0x0A) {
  u32 src = op1(instruction);
  u32 sp = op2(instruction);
  u32 value = emu->r[src];
  u32 address = emu->r[sp];
  emulator_write_mem_32(emu, address, value);
  emu->r[sp] -= 4;
  emu->pc += 2;
}

INSTRUCTION(pop, 0x0B) {
  u32 dst = op1(instruction);
  u32 sp = op2(instruction);
  emu->r[sp] += 4;
  u32 address = emu->r[sp];
  u32 value = emulator_read_mem_32(emu, address);
  emu->r[dst] = value;
  emu->pc += 2;
}

INSTRUCTION(movm_from, 0x0C) {
  u32 dst = op1(instruction);
  u32 src = op2(instruction);
  emu->r[dst] = emu->m[src];
  emu->pc += 2;
}

INSTRUCTION(movm_to, 0x0D) {
  u32 dst = op2(instruction);
  u32 src = op1(instruction);
  fprintf(stderr, "MOVM to m[%u] = 0x%08X (r%d)\n", dst, emu->r[src], src);
  emu->m[dst] = emu->r[src];
  emu->pc += 2;
}

INSTRUCTION(syscall_imm, 0x0E) {
  u32 syscall_number = instruction & 0x3FF;
  do_syscall(emu, syscall_number);
  emu->pc += 2;
}

INSTRUCTION(syscall_reg, 0x0F) {
  u32 reg = op2(instruction);
  if (op1(instruction) != 0) {
    do_illegal_instruction(emu, instruction);
    return;
  }
  u32 syscall_number = emu->r[reg] & 0x3FF;
  do_syscall(emu, syscall_number);
  emu->pc += 2;
}

INSTRUCTION(add_reg, 0x20) {
  u32 dst = op1(instruction);
  u32 src = op2(instruction);
  emu->r[dst] = emu->r[dst] + emu->r[src];
  emu->pc += 2;
}

INSTRUCTION(add_imm, 0x28) {
  u32 dst = op1(instruction);
  u32 imm = op2(instruction);
  emu->r[dst] = emu->r[dst] + imm;
  emu->pc += 2;
}

INSTRUCTION(sub_reg, 0x21) {
  u32 dst = op1(instruction);
  u32 src = op2(instruction);
  emu->r[dst] = emu->r[dst] - emu->r[src];
  emu->pc += 2;
}

INSTRUCTION(sub_imm, 0x29) {
  u32 dst = op1(instruction);
  u32 imm = op2(instruction);
  emu->r[dst] = emu->r[dst] - imm;
  emu->pc += 2;
}

INSTRUCTION(and_reg, 0x22) {
  u32 dst = op1(instruction);
  u32 src = op2(instruction);
  emu->r[dst] = emu->r[dst] & emu->r[src];
  emu->pc += 2;
}

INSTRUCTION(and_imm, 0x2A) {
  u32 dst = op1(instruction);
  u32 imm = op2(instruction);
  emu->r[dst] = emu->r[dst] & imm;
  emu->pc += 2;
}

INSTRUCTION(or, 0x23) {
  u32 dst = op1(instruction);
  u32 src = op2(instruction);
  emu->r[dst] = emu->r[dst] | emu->r[src];
  emu->pc += 2;
}

INSTRUCTION(xor, 0x24) {
  u32 dst = op1(instruction);
  u32 src = op2(instruction);
  emu->r[dst] = emu->r[dst] ^ emu->r[src];
  emu->pc += 2;
}

INSTRUCTION(not, 0x25) {
  u32 dst = op1(instruction);
  u32 src = op2(instruction);
  emu->r[dst] = ~emu->r[src];
  emu->pc += 2;
}

INSTRUCTION(shl_imm, 0x2E) {
  u32 dst = op1(instruction);
  u32 imm = op2(instruction);
  emu->r[dst] = emu->r[dst] << imm;
  emu->pc += 2;
}

INSTRUCTION(shl_reg, 0x26) {
  u32 dst = op1(instruction);
  u32 src = op2(instruction);
  u32 shift = emu->r[src] & 0x1F;
  emu->r[dst] = emu->r[dst] << shift;
  emu->pc += 2;
}

INSTRUCTION(shr_imm, 0x2F) {
  u32 dst = op1(instruction);
  u32 imm = op2(instruction);
  emu->r[dst] = emu->r[dst] >> imm;
  emu->pc += 2;
}

INSTRUCTION(shr_reg, 0x27) {
  u32 dst = op1(instruction);
  u32 src = op2(instruction);
  u32 shift = emu->r[src] & 0x1F;
  emu->r[dst] = emu->r[dst] >> shift;
  emu->pc += 2;
}

INSTRUCTION(mul, 0x2B) {
  u32 dst = op1(instruction);
  u32 src = op2(instruction);
  u64 result = (u64)emu->r[dst] * (u64)emu->r[src];
  emu->r[dst] = (u32)(result >> 32);
  emu->r[src] = (u32)(result & 0xFFFFFFFF);
  emu->pc += 2;
}

INSTRUCTION(div, 0x2C) {
  u32 dst = op1(instruction);
  u32 src = op2(instruction);
  if (emu->r[src] == 0) {
    do_illegal_instruction(emu, instruction);
    return;
  }
  u32 quotient = emu->r[dst] / emu->r[src];
  u32 remainder = emu->r[dst] % emu->r[src];
  emu->r[dst] = quotient;
  emu->r[src] = remainder;
  emu->pc += 2;
}

void breakpoint(emulator *emu) {
  emu->breakpoint_hit = true;
}

INSTRUCTION(mov, 0x2D) {
  u32 dst = op1(instruction);
  u32 src = op2(instruction);
  emu->r[dst] = emu->r[src];
  emu->pc += 2;
  if (dst == 0 && src == 0) {
    breakpoint(emu);
  }
}

INSTRUCTION(bz_reg, 0x10) {
  u32 reg = op1(instruction);
  u32 target = op2(instruction);
  if (emu->r[reg] == 0) {
    emu->pc = emu->r[target];
  } else {
    emu->pc += 2;
  }
}

INSTRUCTION(bz_rel, 0x18) {
  u32 reg = op1(instruction);
  i32 displacement = op2(instruction);
  displacement = sign_extend(displacement, 5) << 1; // word aligned
  if (emu->r[reg] == 0) {
    emu->pc = emu->pc + 2 + displacement;
  } else {
    emu->pc += 2;
  }
}

INSTRUCTION(bnz_reg, 0x11) {
  u32 reg = op1(instruction);
  u32 target = op2(instruction);
  if (emu->r[reg] != 0) {
    emu->pc = emu->r[target];
  } else {
    emu->pc += 2;
  }
}

INSTRUCTION(bnz_rel, 0x19) {
  u32 reg = op1(instruction);
  i32 displacement = op2(instruction);
  displacement = sign_extend(displacement, 5) << 1; // word aligned
  if (emu->r[reg] != 0) {
    emu->pc = emu->pc + 2 + displacement;
  } else {
    emu->pc += 2;
  }
}

INSTRUCTION(blt_reg, 0x12) {
  u32 reg = op1(instruction);
  u32 target = op2(instruction);
  if ((i32)emu->r[reg] < 0) {
    emu->pc = emu->r[target];
  } else {
    emu->pc += 2;
  }
}

INSTRUCTION(blt_rel, 0x1A) {
  u32 reg = op1(instruction);
  i32 displacement = op2(instruction);
  displacement = sign_extend(displacement, 5) << 1; // word aligned
  if ((i32)emu->r[reg] < 0) {
    emu->pc = emu->pc + 2 + displacement;
  } else {
    emu->pc += 2;
  }
}

INSTRUCTION(bgt_reg, 0x13) {
  u32 reg = op1(instruction);
  u32 target = op2(instruction);
  if ((i32)emu->r[reg] > 0) {
    emu->pc = emu->r[target];
  } else {
    emu->pc += 2;
  }
}

INSTRUCTION(bgt_rel, 0x1B) {
  u32 reg = op1(instruction);
  i32 displacement = op2(instruction);
  displacement = sign_extend(displacement, 5) << 1; // word aligned
  if ((i32)emu->r[reg] > 0) {
    emu->pc = emu->pc + 2 + displacement;
  } else {
    emu->pc += 2;
  }
}

INSTRUCTION(ble_reg, 0x14) {
  u32 reg = op1(instruction);
  u32 target = op2(instruction);
  if ((i32)emu->r[reg] <= 0) {
    emu->pc = emu->r[target];
  } else {
    emu->pc += 2;
  }
}

INSTRUCTION(ble_rel, 0x1C) {
  u32 reg = op1(instruction);
  i32 displacement = op2(instruction);
  displacement = sign_extend(displacement, 5) << 1; // word aligned
  if ((i32)emu->r[reg] <= 0) {
    emu->pc = emu->pc + 2 + displacement;
  } else {
    emu->pc += 2;
  }
}

INSTRUCTION(bge_reg, 0x15) {
  u32 reg = op1(instruction);
  u32 target = op2(instruction);
  if ((i32)emu->r[reg] >= 0) {
    emu->pc = emu->r[target];
  } else {
    emu->pc += 2;
  }
}

INSTRUCTION(bge_rel, 0x1D) {
  u32 reg = op1(instruction);
  i32 displacement = op2(instruction);
  displacement = sign_extend(displacement, 5) << 1; // word aligned
  if ((i32)emu->r[reg] >= 0) {
    emu->pc = emu->pc + 2 + displacement;
  } else {
    emu->pc += 2;
  }
}

INSTRUCTION(jmp_reg, 0x16) {
  u32 target = op2(instruction);
  if (op1(instruction) != 0) {
    do_illegal_instruction(emu, instruction);
    return;
  }
  emu->pc = emu->r[target];
}

INSTRUCTION(jmp_rel, 0x1E) {
  i32 displacement = instruction & 0x3FF;
  displacement = sign_extend(displacement, 10) << 1; // word aligned
  emu->pc = emu->pc + 2 + displacement;
}

INSTRUCTION(call_reg, 0x17) {
  u32 target = op2(instruction);
  u32 link_reg = op1(instruction);
  emu->r[link_reg] = emu->pc + 2;
  emu->pc = emu->r[target];
}

INSTRUCTION(call_rel, 0x1F) {
  i32 displacement = instruction & 0x1F;
  displacement = sign_extend(displacement, 5) << 1; // word aligned
  u32 link_reg = (instruction >> 5) & 0x1F;
  emu->r[link_reg] = emu->pc + 2;
  emu->pc = emu->pc + 2 + displacement;
}

void instruction_ld_imm(emulator *emu, u16 instruction) {
  u32 imm = instruction & 0xFF;
  u32 dst = (instruction >> 8) & 0x1F;
  imm = sign_extend(imm, 8);
  emu->r[dst] = imm;
  emu->pc += 2;
}

void instruction_ld_rel(emulator *emu, u16 instruction) {
  u32 displacement = instruction & 0xFF;
  u32 dst = (instruction >> 8) & 0x1F;
  displacement = sign_extend(displacement, 8) << 2; // dword aligned
  u32 addr = (emu->pc + displacement + 2) & 0xFFFFFFFC;
  //fprintf(stderr, "LD_REL: Loading from address 0x%08X\n", addr);
  // Read this from the instruction cache
  u32 data = emulator_read_instruction_32(emu, addr);
  emu->r[dst] = data;
  emu->pc += 2;
}

static void constructor test_init() {
  for (int i = 0; i < 64; i++) {
    if (i >= 0x30 && i < 0x38) {
      if (jump_table[i]) {
        fprintf(
            stderr,
            "Opcode 0x%02X already registered as %s, cannot register ld_imm\n",
            i, jump_table_names[i]);
        exit(1);
      }
      jump_table[i] = instruction_ld_imm;
      jump_table_names[i] = "ld_imm";
      continue;
    }
    if (i >= 0x38 && i < 0x40) {
      if (jump_table[i]) {
        fprintf(
            stderr,
            "Opcode 0x%02X already registered as %s, cannot register ld_rel\n",
            i, jump_table_names[i]);
        exit(1);
      }
      jump_table[i] = instruction_ld_rel;
      jump_table_names[i] = "ld_rel";
      continue;
    }
    if (!jump_table[i]) {
      jump_table[i] = do_illegal_instruction;
    }
  }
}

static int run_instruction(emulator *emu) {
  u16 instruction = emulator_read_instruction_16(emu, emu->pc);
  u16 opcode = (instruction >> 10) & 0x3F;
  /*fprintf(stderr, "PC=0x%08X Instruction=0x%04X Opcode=0x%02X (%s)\n", emu->pc,
          instruction, opcode,
          jump_table_names[opcode] ? jump_table_names[opcode] : "unknown"); */
  instruction_handler handler = jump_table[opcode];
  handler(emu, instruction);
  int cycles =
      1; // For now, every instruction takes 1 cycle (not actually true)
  return cycles;
}
