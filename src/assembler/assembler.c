#include "assembler.h"
#include "operand.h"
#include "parser.h"
#include <assert.h>
#include <list.h>
#include <map.h>
#include <stdint.h>
#include <stdio.h>
// tolower
#include <ctype.h>

typedef uint32_t u32;
typedef int32_t i32;
typedef uint16_t u16;
typedef int16_t i16;
typedef uint8_t u8;
typedef int8_t i8;

typedef bool (*as_directive_handler)(as_assembler *assembler,
                                     as_node_directive *directive);

typedef bool (*as_instruction_handler)(as_assembler *assembler,
                                       as_node_instruction *instruction);

// We also can disassemble instructions, which is handled by this function type
typedef void (*as_instruction_disassembler)(as_assembler *assembler,
                                            u16 instruction, FILE *out);

typedef struct {
  as_node_instruction *instruction;
  size_t
      address; // Address in the binary image where this instruction is located
               //
  u16 encoded_inst; // The encoded instruction without resolving labels/literals
  u8 operand;       // The operand number that needs to be resolved
  u8 width;         // The width in bits of the operand to resolve
                    // For now, all resolved operands are the least significant bits
  u8 shift;         // How much to shift the resolved operand left before
                    // inserting it into the instruction. This is needed for
                    // PC-relative addressing where the displacement is
                    // in words or dwords, not bytes.
} unresolved_instruction;

typedef struct {
  u32 address; // address of the lieteral table in the binary image
  u32 ptr;     // Current literal table pointer
  u32 size;    // Size in bytes of the literal table
} literal_table_entry;

struct as_assembler {
  map *labels;          // Maps label identifiers to memory addresses
  unsigned char *image; // The binary image being constructed
  u32 image_size;       // Current size of the binary image
  u32 image_capacity;   // Capacity of the binary image
  u32 current_address;  // Current address in the binary image where we are
                        // assembling to
  list *unresolved_instructions; // List of instruction_with_address
  list *literal_tables;          // A list of literal tables
  list *unresolved_dwords; // A list of unresolved dword entries with labels
};

static void advance_address(as_assembler *assembler, size_t amount) {
  assembler->current_address += amount;
  if (assembler->current_address > assembler->image_size) {
    assembler->image_size = assembler->current_address;
  }
  if (assembler->image_size > assembler->image_capacity) {
    // Need to grow the image
    size_t new_capacity = assembler->image_capacity * 2;
    while (new_capacity < assembler->image_size) {
      new_capacity += 8192; // Grow in 8KB increments
    }
    unsigned char *new_image =
        (unsigned char *)realloc(assembler->image, new_capacity);
    if (!new_image) {
      fprintf(stderr, "Failed to allocate memory for binary image\n");
      exit(1);
    }
    memset(new_image + assembler->image_capacity, 0,
           new_capacity - assembler->image_capacity);
    assembler->image = new_image;
    assembler->image_capacity = new_capacity;
  }
}

static void write_image(as_assembler *assembler, const char *data,
                        size_t length) {

  u32 address = assembler->current_address;
  advance_address(assembler, length);
  memcpy(assembler->image + address, data, length);
}

static bool _write_instruction(as_assembler *assembler, u8 opcode, u8 operand1,
                               u8 operand2) {
  /*fprintf(stderr,
          "Writing instruction at address %u: opcode=0x%02X, operand1=0x%02X, "
          "operand2=0x%02X\n",
          assembler->current_address, opcode, operand1, operand2);*/
  if (assembler->current_address & 0x1) {
    fprintf(stderr, "Error: Instruction address is not aligned to 2 bytes\n");
  }
  if (opcode > 0x3F) {
    fprintf(stderr, "Error: Opcode 0x%02X is out of range (must be 0-63)\n",
            opcode);
    return false;
  }
  if (operand1 > 0x1F) {
    fprintf(stderr, "Error: Operand1 0x%02X is out of range (must be 0-31)\n",
            operand1);
    return false;
  }
  if (operand2 > 0x1F) {
    fprintf(stderr, "Error: Operand2 0x%02X is out of range (must be 0-31)\n",
            operand2);
    return false;
  }
  u16 instruction = (opcode << 10) | (operand1 << 5) | (operand2);
  // Make sure we are in little endian
  instruction = htole16(instruction);
  write_image(assembler, (const char *)&instruction, sizeof(instruction));
  return true;
}

#define write_instruction(assembler, opcode, operand1, operand2)               \
  ({                                                                           \
    /* fprintf(stderr, "%s: ", __func__); */                                   \
    _write_instruction(assembler, opcode, operand1, operand2);                 \
  });

static bool write_unresolved_instruction(as_assembler *assembler,
                                         as_node_instruction *instruction,
                                         u16 encoded_inst, u8 operand,
                                         u8 width, u8 shift) {
  // Take ownership of the instruction node
  as_node *n = as_node_base(instruction);
  as_node_ref(n);
  unresolved_instruction *iwa = malloc(sizeof(unresolved_instruction));
  assert(iwa);
  iwa->instruction = instruction;
  iwa->address = assembler->current_address;
  iwa->encoded_inst = encoded_inst;
  iwa->operand = operand;
  iwa->width = width;
  iwa->shift = shift;
  list_add(assembler->unresolved_instructions, iwa);
  advance_address(assembler, 2);
  return true;
}

static bool add_literal_table(as_assembler *assembler, u32 address, u32 size) {
  literal_table_entry *entry = malloc(sizeof(literal_table_entry));
  if (!entry) {
    fprintf(stderr, "Failed to allocate memory for literal table entry\n");
    return false;
  }
  entry->address = address;
  entry->ptr = 0;
  entry->size = size;
  list_add(assembler->literal_tables, entry);
  advance_address(assembler, size);
  return true;
}

typedef struct {
  u32 address;
  char label[];
} unresolved_dword_entry;

static bool add_unresolved_dword(as_assembler *assembler, u32 address,
                                 const char *label) {
  size_t label_len = strlen(label);
  unresolved_dword_entry *entry =
      malloc(sizeof(unresolved_dword_entry) + label_len + 1);
  if (!entry) {
    fprintf(stderr, "Failed to allocate memory for unresolved dword entry\n");
    return false;
  }
  entry->address = address;
  strcpy(entry->label, label);
  list_add(assembler->unresolved_dwords, entry);
  return true;
}

static i16 get_label_displacement(as_assembler *assembler, const char *label,
                                  size_t current_address, bool *found,
                                  bool *error, int width) {
  map_kv_pair *pair = map_get2(assembler->labels, label);
  if (!pair) {
    *found = false;
    *error = false;
    return 0;
  }
  u32 addr_ptr = (u32)(uintptr_t)pair->value;
  size_t label_address = (size_t)(uintptr_t)addr_ptr;
  i32 displacement = (i32)label_address - (i32)current_address;
  // Adjust for the fact that the PC is always 2 bytes ahead
  displacement -= 2;
  // Check if the displacement fits in the given width (in bits)
  // Recall that the displacement points to 16-bit words, so we need to divide
  // by 2
  int mask = (1 << (width - 1)) - 1;
  i32 max_size = mask;
  i32 min_size = ~mask;
  /*fprintf(stderr,
          "Label '%s' at address %zu, current address %zu, displacement=%d, "
          "width=%d bits (min=%d, max=%d)\n",
          label, label_address, current_address, displacement, width, min_size,
          max_size); */
  if (displacement < min_size || displacement > max_size) {
    fprintf(stderr,
            "Error: Label '%s' at address %zu is out of range for %d-bit "
            "displacement from current address %zu (displacement=%d, min=%d, "
            "max=%d)\n",
            label, label_address, width, current_address, displacement,
            min_size, max_size);
    *error = true;
    *found = true;
    return 0;
  }
  *found = true;
  return (i16)(displacement);
}

static map *directive_hamdlers =
    NULL; // Maps directive names to handler functions
static map *instruction_handlers =
    NULL; // Maps instruction mnemonics to handler functions

#define report_instruction_error(instr, message, ...)                          \
  do {                                                                         \
    fprintf(stderr, "Error: " message " in instruction '%s':\n",               \
            ##__VA_ARGS__, as_node_instruction_mnemonic(instr));               \
  } while (0)

static bool check_num_operands(as_node_instruction *instruction, int expected) {
  int count = as_node_instruction_operand_count(instruction);
  if (count != expected) {
    report_instruction_error(instruction, "Incorrect number of operands");
    fprintf(stderr, "\tExpected %d but got %d\n", expected, count);
    return false;
  }
  return true;
}

#define CHECK_NUM_OPERANDS(expected)                                           \
  do {                                                                         \
    if (!check_num_operands(instruction, expected)) {                          \
      return false;                                                            \
    }                                                                          \
  } while (0)

static bool check_max_operands(as_node_instruction *instruction, int max) {
  int count = as_node_instruction_operand_count(instruction);
  if (count > max) {
    report_instruction_error(instruction, "Too many operands");
    fprintf(stderr, "\tExpected at most %d but got %d\n", max, count);
    return false;
  }
  return true;
}

#define CHECK_MAX_OPERANDS(max)                                                \
  do {                                                                         \
    if (!check_max_operands(instruction, max)) {                               \
      return false;                                                            \
    }                                                                          \
  } while (0)

static bool check_register(as_operand *operand,
                           as_node_instruction *instruction, int index) {
  if (as_operand_get_type(operand) != NODE_OPERAND_TYPE_REGISTER) {
    report_instruction_error(instruction, "Operand is not a register");
    fprintf(stderr, "\tOperand %d is of type %s, expected REGISTER\n", index,
            as_operand_type_to_string(as_operand_get_type(operand)));
    return false;
  }
  long reg_num = as_operand_get_integer(operand);
  if (reg_num < 0 || reg_num > 31) {
    report_instruction_error(instruction, "Register number out of range");
    fprintf(stderr, "\tRegister number %ld is out of range (must be 0-31)\n",
            reg_num);
    return false;
  }
  return true;
}

static bool check_register_indirect(as_operand *operand,
                                    as_node_instruction *instruction,
                                    int index) {
  if (as_operand_get_type(operand) != NODE_OPERAND_TYPE_REGISTER_INDIRECT) {
    report_instruction_error(instruction, "Operand is not a register indirect");
    fprintf(stderr, "\tOperand %d is of type %s, expected REGISTER_INDIRECT\n",
            index, as_operand_type_to_string(as_operand_get_type(operand)));
    return false;
  }
  long reg_num = as_operand_get_integer(operand);
  if (reg_num < 0 || reg_num > 31) {
    report_instruction_error(instruction, "Register number out of range");
    fprintf(stderr, "\tRegister number %ld is out of range (must be 0-31)\n",
            reg_num);
    return false;
  }
  return true;
}

#define CHECK_REGISTER(operand, index)                                         \
  do {                                                                         \
    if (!check_register(operand, instruction, index)) {                        \
      return false;                                                            \
    }                                                                          \
  } while (0)

#define CHECK_REGISTER_INDIRECT(operand, index)                                \
  do {                                                                         \
    if (!check_register_indirect(operand, instruction, index)) {               \
      return false;                                                            \
    }                                                                          \
  } while (0)

#define CHECK_BOTH_REGISTERS(op1, op2)                                         \
  do {                                                                         \
    CHECK_NUM_OPERANDS(2);                                                     \
    CHECK_REGISTER(op1, 0);                                                    \
    CHECK_REGISTER(op2, 1);                                                    \
  } while (0)

static void disassemble_unknown(as_assembler *assembler, u16 instruction,
                                FILE *out) {
  fprintf(out, ".word 0x%04X ; unknown/illegal instruction\n", instruction);
}

// Helper macros for declaring handlers
#define DIRECTIVE(name)                                                        \
  bool as_assemble_directive_##name(as_assembler *assembler,                   \
                                    as_node_directive *directive)
#define ASSEMBLE(name)                                                         \
  bool as_assemble_instruction_##name(as_assembler *assembler,                 \
                                      as_node_instruction *instruction)
#define MAP_DIRECTIVE(name) {#name, (void *)as_assemble_directive_##name}
#define MAP_ASSEMBLER(name) {#name, (void *)as_assemble_instruction_##name}
#define MAP_ASSEMBLER_ALIAS(alias, name)                                       \
  {#alias, (void *)as_assemble_instruction_##name}
#define DISASSEMBLE(name)                                                      \
  void as_disassemble_##name(as_assembler *assembler, u16 instruction,         \
                             FILE *out)
#define MAP_DISASSEMBLER(opcode, name) [opcode] = as_disassemble_##name

ASSEMBLE(ill) {
  CHECK_NUM_OPERANDS(0);
  write_instruction(assembler, 0, 0, 0);
  return true;
}

// Architecturally defined illegal instruction handler
DISASSEMBLE(ill) {
  if (instruction != 0) {
    disassemble_unknown(assembler, instruction, out);
  } else {
    fprintf(out, "ill\n");
  }
}

ASSEMBLE(reti) {
  CHECK_NUM_OPERANDS(0);
  write_instruction(assembler, 1, 0, 0);
  return true;
}

DISASSEMBLE(reti) {
  if (instruction != 0x0400) {
    disassemble_unknown(assembler, instruction, out);
  } else {
    fprintf(out, "reti\n");
  }
}

enum load_store_type { LOAD, LOAD_SIGNED, STORE };

enum load_store_width {
  WIDTH_BYTE,
  WIDTH_WORD,
  WIDTH_LONG,
};

bool as_assemble_load_store(as_assembler *assembler,
                            as_node_instruction *instruction,
                            enum load_store_type type,
                            enum load_store_width width) {
  CHECK_NUM_OPERANDS(2);
  as_operand *dest = as_node_instruction_operand(instruction, 0);
  as_operand *src = as_node_instruction_operand(instruction, 1);
  CHECK_REGISTER(dest, 0); // Conusingly, "dest" just means the register being
                           // loaded to or stored from
  int opcode;
  switch (width) {
  case WIDTH_BYTE:
    opcode = 0x6;
    break;
  case WIDTH_WORD:
    opcode = 0x4;
    break;
  case WIDTH_LONG:
    opcode = 0x2;
    break;
  }
  opcode |= (type == STORE) ? 1 : 0;
  // Special cases for signed loads
  if (type == LOAD_SIGNED) {
    if (width == WIDTH_BYTE) {
      opcode = 0x8;
    } else if (width == WIDTH_WORD) {
      opcode = 0x9;
    } else {
      report_instruction_error(instruction,
                               "LOAD_SIGNED is not valid with WIDTH_LONG");
      return false;
    }
  }

  switch (as_operand_get_type(src)) {
  case NODE_OPERAND_TYPE_REGISTER_INDIRECT: {
    u8 reg_dest = (u8)as_operand_get_integer(dest);
    u8 reg_src = (u8)as_operand_get_integer(src);
    return write_instruction(assembler, opcode, reg_dest, reg_src);
  } break;
  case NODE_OPERAND_TYPE_LABEL:
  case NODE_OPERAND_TYPE_INTEGER:
    fprintf(stderr,
            "Error: Load/store with label or immediate not implemented yet\n");
    advance_address(assembler, 2); // Reserve space for the instruction
    return true;
  default:
    report_instruction_error(instruction,
                             "Unsupported operand type for load/store source");
    fprintf(stderr,
            "\tOperand 1 is of type %s, expected REGISTER_INDIRECT, label, or "
            "immediate\n",
            as_operand_type_to_string(as_operand_get_type(src)));
    return false;
  }
  return true;
}

void as_disassemble_load_store(as_assembler *assembler, u16 instruction,
                               FILE *out) {
  u8 opcode = (instruction >> 10) & 0x3F;
  u8 operand1 = (instruction >> 5) & 0x1F;
  u8 operand2 = instruction & 0x1F;
  switch (opcode) {
  case 0x6:
    fprintf(out, "ld.b r%u, [r%u]\n", operand1, operand2);
    break;
  case 0x7:
    fprintf(out, "st.b r%u, [r%u]\n", operand1, operand2);
    break;
  case 0x4:
    fprintf(out, "ld.w r%u, [r%u]\n", operand1, operand2);
    break;
  case 0x5:
    fprintf(out, "st.w r%u, [r%u]\n", operand1, operand2);
    break;
  case 0x2:
    fprintf(out, "ld r%u, [r%u]\n", operand1, operand2);
    break;
  case 0x3:
    fprintf(out, "st r%u, [r%u]\n", operand1, operand2);
    break;
  case 0x8:
    fprintf(out, "ld.bs r%u, [r%u]\n", operand1, operand2);
    break;
  case 0x9:
    fprintf(out, "ld.ws r%u, [r%u]\n", operand1, operand2);
    break;
  default: {
    u8 opcode = (instruction >> 13) & 0x7;
    u8 reg = (instruction >> 8) & 0x1F;
    u8 operand = instruction & 0xFF;
    if (opcode == 0b110) {
      fprintf(out, "ld r%u, 0x%02X\n", reg, operand);
    } else if (opcode == 0b111) {
      i32 o = operand;
      if (o & 0x80) {
        o = ~(0xFF) | o; // Sign extend
      }
      // Shift to the left because we are addressing words, not bytes
      o <<= 1;
      fprintf(out, "ld r%u, [%i]; +/i PC\n", reg, o);
    } else {
      disassemble_unknown(assembler, instruction, out);
    }
  } break;
  }
}

// Load immediate
ASSEMBLE(ld) {
  as_operand *dest = as_node_instruction_operand(instruction, 0);
  as_operand *src = as_node_instruction_operand(instruction, 1);
  CHECK_REGISTER(dest, 0);
  u8 reg_dest = (u8)as_operand_get_integer(dest);
  switch (as_operand_get_type(src)) {
  case NODE_OPERAND_TYPE_INTEGER: {
    long value = as_operand_get_integer(src);
    int mask = (1 << 8) - 1;
    if (value & ~mask) {
      // We have to create a literal table entry
      u16 inst = (0b111 << 13) | (reg_dest << 8);
      write_unresolved_instruction(assembler, instruction, inst, 1, 8, 2);
      return true;
    }
    u8 imm = (u8)(value & mask);
    // Manually encode this instruction since it's a special case
    u16 inst = (0b110 << 13) | (reg_dest << 8) | imm;
    inst = htole16(inst);
    write_image(assembler, (const char *)&inst, sizeof(inst));
    return true;
  } break;
  case NODE_OPERAND_TYPE_INTEGER_INDIRECT: {
    long displacement = as_operand_get_integer(src);
    if (displacement & 0x1) {
      report_instruction_error(instruction,
                               "Displacement must be aligned to 2 bytes");
      return false;
    }
    displacement >>= 1; // Convert to word displacement
    int mask = 0xFF;
    int abs_displacement = displacement;
    if (displacement < 0) {
      abs_displacement = -displacement - 1;
    }
    if (abs_displacement & ~mask) {
      report_instruction_error(
          instruction,
          "Displacement out of range for load immediate with PC-relative "
          "addressing (-256 to 255 bytes)");
      return false;
    }
    u8 reg_dest = (u8)as_operand_get_integer(dest);
    u8 imm = (u8)(displacement & mask);
    u16 inst = (0b111 << 13) | (reg_dest << 8) | imm;
    inst = htole16(inst);
    write_image(assembler, (const char *)&inst, sizeof(inst));
    return true;
  } break;
  case NODE_OPERAND_TYPE_LABEL:
  case NODE_OPERAND_TYPE_LABEL_INDIRECT:
    // Resolve to label
    u16 inst = (0b111 << 13) | (reg_dest << 8);
    write_unresolved_instruction(assembler, instruction, inst, 1, 8, 2);
    return true;
    break;
  case NODE_OPERAND_TYPE_REGISTER_INDIRECT:
    return as_assemble_load_store(assembler, instruction, LOAD, WIDTH_LONG);
    break;
  default:
    report_instruction_error(
        instruction, "Unsupported operand type %s for load: '%s'",
        as_operand_type_to_string(as_operand_get_type(src)),
        as_operand_get_value(src));
  }
  return false;
}

ASSEMBLE(st) {
  return as_assemble_load_store(assembler, instruction, STORE, WIDTH_LONG);
}

ASSEMBLE(ldw) {
  return as_assemble_load_store(assembler, instruction, LOAD, WIDTH_WORD);
}

ASSEMBLE(stw) {
  return as_assemble_load_store(assembler, instruction, STORE, WIDTH_WORD);
}

ASSEMBLE(ldb) {
  return as_assemble_load_store(assembler, instruction, LOAD, WIDTH_BYTE);
}

ASSEMBLE(stb) {
  return as_assemble_load_store(assembler, instruction, STORE, WIDTH_BYTE);
}

ASSEMBLE(ldbs) {
  return as_assemble_load_store(assembler, instruction, LOAD_SIGNED,
                                WIDTH_BYTE);
}

ASSEMBLE(ldws) {
  return as_assemble_load_store(assembler, instruction, LOAD_SIGNED,
                                WIDTH_WORD);
}

ASSEMBLE(push) {
  CHECK_MAX_OPERANDS(2);
  u8 reg_dest, reg_src;
  as_operand *reg1 = as_node_instruction_operand(instruction, 0);
  as_operand *reg2 = as_node_instruction_operand(instruction, 1);
  CHECK_REGISTER(reg1, 0);
  reg_dest = (u8)as_operand_get_integer(reg1);
  if (as_node_instruction_operand_count(instruction) == 1) {
    // Push to stack
    reg_src = 30; // Stack pointer
  } else {
    CHECK_REGISTER_INDIRECT(reg2, 1);
    reg_src = (u8)as_operand_get_integer(reg2);
  }
  return write_instruction(assembler, 0x0A, reg_dest, reg_src);
}

DISASSEMBLE(push) {
  u8 opcode = (instruction >> 10) & 0x3F;
  u8 operand1 = (instruction >> 5) & 0x1F;
  u8 operand2 = instruction & 0x1F;
  assert(opcode == 0x0A);
  fprintf(out, "push r%u, [r%u]\n", operand1, operand2);
}

ASSEMBLE(pop) {
  CHECK_MAX_OPERANDS(2);
  u8 reg_dest, reg_src;
  as_operand *reg1 = as_node_instruction_operand(instruction, 0);
  CHECK_REGISTER(reg1, 0);
  reg_dest = (u8)as_operand_get_integer(reg1);
  if (as_node_instruction_operand_count(instruction) == 1) {
    reg_src = 30; // Stack pointer
  } else {
    as_operand *reg2 = as_node_instruction_operand(instruction, 1);
    CHECK_REGISTER_INDIRECT(reg2, 1);
    reg_src = (u8)as_operand_get_integer(reg2);
  }
  return write_instruction(assembler, 0x0B, reg_dest, reg_src);
}

DISASSEMBLE(pop) {
  u8 opcode = (instruction >> 10) & 0x3F;
  u8 operand1 = (instruction >> 5) & 0x1F;
  u8 operand2 = instruction & 0x1F;
  assert(opcode == 0x0B);
  fprintf(out, "pop r%u, [r%u]\n", operand1, operand2);
}

static int get_machine_reg_num(as_operand *operand,
                               as_node_instruction *instruction, int index) {
  // Machine registers are parsed as labels but must be in the form m0-m31
  if (as_operand_get_type(operand) != NODE_OPERAND_TYPE_LABEL) {
    return -1;
  }
  const char *val = as_operand_get_value(operand);
  if (val[0] != 'm') {
    return -1;
  }
  int reg_num = atoi(val + 1);
  if (reg_num < 0 || reg_num > 31) {
    report_instruction_error(instruction,
                             "Machine register number out of range");
    fprintf(stderr,
            "\tMachine register number %d is out of range (must be 0-31)\n",
            reg_num);
    return -1;
  }
  return reg_num;
}

ASSEMBLE(movm) {
  CHECK_NUM_OPERANDS(2);
  as_operand *op1 = as_node_instruction_operand(instruction, 0);
  as_operand *op2 = as_node_instruction_operand(instruction, 1);
  int reg_num1 = get_machine_reg_num(op1, instruction, 0);
  int reg_num2 = get_machine_reg_num(op2, instruction, 1);
  int reg, mreg;
  bool to_reg = false;
  if (as_operand_get_type(op1) == NODE_OPERAND_TYPE_REGISTER) {
    if (reg_num2 == -1) {
      report_instruction_error(instruction,
                               "Second operand must be a machine register");
      return false;
    }
    mreg = reg_num2;
    reg = (int)as_operand_get_integer(op1);
    to_reg = true;
  } else if (as_operand_get_type(op2) == NODE_OPERAND_TYPE_REGISTER) {
    if (reg_num1 == -1) {
      report_instruction_error(instruction,
                               "First operand must be a machine register");
      return false;
    }
    mreg = reg_num1;
    reg = (int)as_operand_get_integer(op2);
  } else {
    report_instruction_error(
        instruction,
        "One operand must be a register and the other a machine register");
    return false;
  }
  if (reg < 0 || reg > 31) {
    report_instruction_error(instruction, "Register number out of range");
    fprintf(stderr, "\tRegister number %d is out of range (must be 0-31)\n",
            reg);
    return false;
  }
  int opcode = to_reg ? 0x0C : 0x0D;
  return write_instruction(assembler, opcode, reg, mreg);
}

DISASSEMBLE(movm) {
  u8 opcode = (instruction >> 10) & 0x3F;
  u8 operand1 = (instruction >> 5) & 0x1F;
  u8 operand2 = instruction & 0x1F;
  if (opcode == 0x0C) {
    fprintf(out, "movm r%u, m%u\n", operand1, operand2);
  } else {
    fprintf(out, "movm m%u, r%u\n", operand2, operand1);
    return;
  }
}

ASSEMBLE(syscall) {
  CHECK_NUM_OPERANDS(1);
  as_operand *op1 = as_node_instruction_operand(instruction, 0);
  if (as_operand_get_type(op1) == NODE_OPERAND_TYPE_INTEGER) {
    long operand_value = as_operand_get_integer(op1);
    if (operand_value < 0 || operand_value > 255) {
      report_instruction_error(instruction, "Syscall number out of range");
      fprintf(stderr, "\tSyscall number %ld is out of range (must be 0-255)\n",
              operand_value);
      return false;
    }
    u8 operand2 = (u8)(operand_value & 0x1F);
    u8 operand1 = (u8)((operand_value >> 5) & 0x07);
    return write_instruction(assembler, 0x0E, operand1, operand2);
  } else if (as_operand_get_type(op1) == NODE_OPERAND_TYPE_REGISTER) {
    CHECK_REGISTER(op1, 0);
    long reg_num = as_operand_get_integer(op1);
    return write_instruction(assembler, 0x0F, 0, (u8)(reg_num & 0x1F));
  } else {
    report_instruction_error(instruction,
                             "Syscall operand must be an integer or register");
    return false;
  }
}

DISASSEMBLE(syscall) {
  u8 opcode = (instruction >> 10) & 0x3F;
  u8 operand1 = (instruction >> 5) & 0x1F;
  u8 operand2 = instruction & 0x1F;
  if (opcode == 0x0E && operand1 <= 7) {
    u8 syscall_num = (operand1 << 5) | operand2;
    fprintf(out, "syscall %u\n", syscall_num);
  } else if (opcode == 0x0F && operand1 == 0) {
    fprintf(out, "syscall r%u\n", operand2);
  } else {
    disassemble_unknown(assembler, instruction, out);
  }
}

bool as_assemble_standard_r2r(const char *name, int opcode,
                              as_assembler *assembler,
                              as_node_instruction *instruction) {
  CHECK_NUM_OPERANDS(2);
  as_operand *op1 = as_node_instruction_operand(instruction, 0);
  as_operand *op2 = as_node_instruction_operand(instruction, 1);
  CHECK_BOTH_REGISTERS(op1, op2);
  u8 reg1 = (u8)as_operand_get_integer(op1);
  u8 reg2 = (u8)as_operand_get_integer(op2);
  return write_instruction(assembler, opcode, reg1, reg2);
}

bool as_disassemble_standard_r2r(const char *name, int opcode,
                                 as_assembler *assembler, u16 instruction,
                                 FILE *out) {
  u8 opcode_extracted = (instruction >> 10) & 0x3F;
  u8 operand1 = (instruction >> 5) & 0x1F;
  u8 operand2 = instruction & 0x1F;
  assert(opcode_extracted == opcode);
  fprintf(out, "%s r%u, r%u\n", name, operand1, operand2);
  return true;
}

bool as_assemble_standard_r2i(const char *name, int opcode,
                              as_assembler *assembler,
                              as_node_instruction *instruction) {
  CHECK_NUM_OPERANDS(2);
  as_operand *op1 = as_node_instruction_operand(instruction, 0);
  as_operand *op2 = as_node_instruction_operand(instruction, 1);
  CHECK_REGISTER(op1, 0);
  if (as_operand_get_type(op2) != NODE_OPERAND_TYPE_INTEGER) {
    report_instruction_error(instruction,
                             "Second operand must be an immediate integer");
    return false;
  }
  long imm_value = as_operand_get_integer(op2);
  if (imm_value < 0 || imm_value > 31) {
    report_instruction_error(instruction, "Immediate value out of range");
    fprintf(stderr, "\tImmediate value %ld is out of range (must be 0-31)\n",
            imm_value);
    return false;
  }
  u8 reg = (u8)as_operand_get_integer(op1);
  u8 imm = (u8)(imm_value & 0x1F);
  return write_instruction(assembler, opcode, reg, imm);
}

void as_disassmble_standard_r2i(const char *name, int opcode,
                                as_assembler *assembler, u16 instruction,
                                FILE *out) {
  u8 opcode_extracted = (instruction >> 10) & 0x3F;
  u8 operand1 = (instruction >> 5) & 0x1F;
  u8 operand2 = instruction & 0x1F;
  assert(opcode_extracted == opcode);
  fprintf(out, "%s r%u, 0x%x\n", name, operand1, operand2);
}

bool as_assemble_standard_alu_inst(const char *name, int opcode_r2r,
                                   int opcode_imm, as_assembler *assembler,
                                   as_node_instruction *instruction) {
  CHECK_NUM_OPERANDS(2);
  as_operand *op1 = as_node_instruction_operand(instruction, 0);
  as_operand *op2 = as_node_instruction_operand(instruction, 1);
  CHECK_REGISTER(op1, 0);
  if (as_operand_get_type(op2) == NODE_OPERAND_TYPE_INTEGER) {
    return as_assemble_standard_r2i(name, opcode_imm, assembler, instruction);
  } else if (as_operand_get_type(op2) == NODE_OPERAND_TYPE_REGISTER) {
    return as_assemble_standard_r2r(name, opcode_r2r, assembler, instruction);
  } else {
    report_instruction_error(instruction,
                             "Second operand must be a register or immediate");
    return false;
  }
}

bool as_disassmble_standard_alu_inst(const char *name, int opcode_r2r,
                                     int opcode_imm, as_assembler *assembler,
                                     u16 instruction, FILE *out) {
  u8 opcode = (instruction >> 10) & 0x3F;
  if (opcode == opcode_r2r) {
    return as_disassemble_standard_r2r(name, opcode_r2r, assembler, instruction,
                                       out);
  } else if (opcode == opcode_imm) {
    as_disassmble_standard_r2i(name, opcode_imm, assembler, instruction, out);
    return true;
  } else {
    disassemble_unknown(assembler, instruction, out);
    return false;
  }
}

#define GEN_STANDARD_R2R_AND_IMM(name, opcode_r2r, opcode_imm)                 \
  ASSEMBLE(name) {                                                             \
    return as_assemble_standard_alu_inst(#name, opcode_r2r, opcode_imm,        \
                                         assembler, instruction);              \
  }                                                                            \
  DISASSEMBLE(name) {                                                          \
    as_disassmble_standard_alu_inst(#name, opcode_r2r, opcode_imm, assembler,  \
                                    instruction, out);                         \
  }

#define GEN_STANDARD_R2R(name, opcode)                                         \
  ASSEMBLE(name) {                                                             \
    return as_assemble_standard_r2r(#name, opcode, assembler, instruction);    \
  }                                                                            \
  DISASSEMBLE(name) {                                                          \
    as_disassemble_standard_r2r(#name, opcode, assembler, instruction, out);   \
  }

GEN_STANDARD_R2R_AND_IMM(add, 0x20, 0x28)
GEN_STANDARD_R2R_AND_IMM(sub, 0x21, 0x29)
GEN_STANDARD_R2R_AND_IMM(and, 0x22, 0x2A)
GEN_STANDARD_R2R_AND_IMM(shl, 0x26, 0x2E)
GEN_STANDARD_R2R_AND_IMM(shr, 0x27, 0x2F)
GEN_STANDARD_R2R(or, 0x23)
GEN_STANDARD_R2R(xor, 0x24)
GEN_STANDARD_R2R(not, 0x25)
GEN_STANDARD_R2R(mul, 0x2B)
GEN_STANDARD_R2R(div, 0x2C)
GEN_STANDARD_R2R(mov, 0x2D)

bool as_assemble_branch_instr(as_assembler *assembler,
                              as_node_instruction *instruction, int opcode_reg,
                              int opcode_rel) {
  CHECK_NUM_OPERANDS(2);
  as_operand *op1 = as_node_instruction_operand(instruction, 0);
  CHECK_REGISTER(op1, 0);
  u8 reg = (u8)as_operand_get_integer(op1);
  // The second operand must be register indirect
  as_operand *op2 = as_node_instruction_operand(instruction, 1);
  if (as_operand_get_type(op2) == NODE_OPERAND_TYPE_REGISTER_INDIRECT) {
    u8 target = (u8)as_operand_get_integer(op2);
    write_instruction(assembler, opcode_reg, reg, target);
    return true;
  } else if (as_operand_get_type(op2) == NODE_OPERAND_TYPE_INTEGER_INDIRECT) {
    long imm_value = as_operand_get_integer(op2);
    if (imm_value < -32 || imm_value > 31) {
      report_instruction_error(instruction, "PC Relative value out of range");
      fprintf(stderr,
              "\tPC relative value %ld is out of range (must be -32 to 31)\n",
              imm_value);
      return false;
    }
    u8 imm = (u8)(imm_value & 0x3F);
    if (imm & 0x1) {
      report_instruction_error(instruction,
                               "Immediate value must be even (word-aligned) "
                               "for branch instructions");
      return false;
    }
    imm >>= 1; // Discard the low bit since it's always zero
    return write_instruction(assembler, opcode_rel, reg, imm);
  } else if (as_operand_get_type(op2) == NODE_OPERAND_TYPE_LABEL) {
    // Unresolved instruction; write a placeholder and add to the list
    // Generate a
    u16 encoded = (opcode_rel << 10) | (reg << 5);
    as_operand_set_type(op2, NODE_OPERAND_TYPE_LABEL_INDIRECT);
    return write_unresolved_instruction(assembler, instruction, encoded, 1, 5, 1);
  } else {
    report_instruction_error(
        instruction,
        "Branch operand must be a register indirect or "
        "a label for branch instructions, got '%s' (%s)",
        as_operand_get_value(op2),
        as_operand_type_to_string(as_operand_get_type(op2)));
    return false;
  }
  return true;
}

void as_disassemble_branch_instr(as_assembler *assembler, u16 instruction,
                                 FILE *out, const char *name) {
  u8 opcode = (instruction >> 10) & 0x3F;
  u8 operand1 = (instruction >> 5) & 0x1F;
  u8 operand2 = instruction & 0x1F;
  if (opcode >= 0x10 && opcode <= 0x15) {
    fprintf(out, "%s r%u, [r%u]\n", name, operand1, operand2);
  } else if (opcode >= 0x18 && opcode <= 0x1D) {
    // This is a PC-relative branch, not a register branch
    i32 disp = (i32)operand2;
    if (disp & 0x10) {
      disp = ~(0x1F) | disp; // Sign extend
    }
    disp <<= 1; // Convert to byte offset
    fprintf(out, "%s r%u, [%i] ; +/i PC\n", name, operand1, disp);
  } else {
    disassemble_unknown(assembler, instruction, out);
  }
}

#define GEN_BRANCH_INSTR(name, opcode_reg, opcode_rel)                         \
  ASSEMBLE(name) {                                                             \
    return as_assemble_branch_instr(assembler, instruction, opcode_reg,        \
                                    opcode_rel);                               \
  }                                                                            \
  DISASSEMBLE(name) {                                                          \
    as_disassemble_branch_instr(assembler, instruction, out, #name);           \
  }

GEN_BRANCH_INSTR(bz, 0x10, 0x18)
GEN_BRANCH_INSTR(bnz, 0x11, 0x19)
GEN_BRANCH_INSTR(blt, 0x12, 0x1A)
GEN_BRANCH_INSTR(bgt, 0x13, 0x1B)
GEN_BRANCH_INSTR(ble, 0x14, 0x1C)
GEN_BRANCH_INSTR(bge, 0x15, 0x1D)

ASSEMBLE(jmp) {
  CHECK_NUM_OPERANDS(1);
  as_operand *op1 = as_node_instruction_operand(instruction, 0);
  if (as_operand_get_type(op1) == NODE_OPERAND_TYPE_REGISTER_INDIRECT) {
    u8 target = (u8)as_operand_get_integer(op1);
    return write_instruction(assembler, 0x16, 0, target);
  } else if (as_operand_get_type(op1) == NODE_OPERAND_TYPE_LABEL) {
    // Unresolved instruction; write a placeholder and add to the list
    u16 encoded = (0x1E << 10);
    as_operand_set_type(op1, NODE_OPERAND_TYPE_LABEL_INDIRECT);
    return write_unresolved_instruction(assembler, instruction, encoded, 0, 10, 1);
  } else if (as_operand_get_type(op1) == NODE_OPERAND_TYPE_INTEGER_INDIRECT) {
    long imm = as_operand_get_integer(op1);
    if (imm < -1024 || imm > 1023) {
      report_instruction_error(instruction, "Immediate value out of range");
      fprintf(stderr,
              "\tImmediate value %ld is out of range (must be -1024 to 1023)\n",
              imm);
      return false;
    }
    if (imm & 0x1) {
      report_instruction_error(instruction,
                               "Immediate value must be even (word-aligned) "
                               "for branch instructions");
      return false;
    }
    imm >>= 1; // Discard the low bit since it's always zero
    u16 instr = (0x1E << 10) | (imm & 0x3FF);
    instr = htole16(instr);
    write_image(assembler, (const char *)&instr, sizeof(instr));
  } else {
    report_instruction_error(
        instruction, "Call operand must be a relative integer, a "
                     "label, or an indirect register for branch instructions");
    return false;
  }
  return true;
}

DISASSEMBLE(jmp) {
  u8 opcode = (instruction >> 10) & 0x3F;
  u8 operand1 = (instruction >> 5) & 0x1F;
  u8 operand2 = instruction & 0x1F;
  if (opcode == 0x16) {
    if (operand1 != 0) {
      disassemble_unknown(assembler, instruction, out);
      return;
    }
    if (operand2 == 31) {
      fprintf(out, "ret ; jmp [r31]\n");
      return;
    }
    fprintf(out, "jmp [r%u]\n", operand2);
    return;
  } else if (opcode == 0x1E) {
    assert(opcode == 0x1E);
    long imm = instruction & 0x3FF; // 10-bit immediate
    if (imm & 0x200) {
      imm |= ~0x3FF; // Sign-extend
    }
    imm <<= 1; // Restore the low bit
    fprintf(out, "jmp [%d]\n", (int)imm);
  } else {
    disassemble_unknown(assembler, instruction, out);
  }
}

ASSEMBLE(ret) {
  // This is the same thing as jmp, but allows for an implicit operand of
  // [r31]
  if (as_node_instruction_operand_count(instruction) == 0) {
    return write_instruction(assembler, 0x16, 0, 31);
  } else {
    CHECK_NUM_OPERANDS(1);
    as_operand *op1 = as_node_instruction_operand(instruction, 0);
    if (as_operand_get_type(op1) != NODE_OPERAND_TYPE_REGISTER_INDIRECT) {
      report_instruction_error(instruction,
                               "Return target must be register indirect");
      return false;
    }
    u8 target = (u8)as_operand_get_integer(op1);
    return write_instruction(assembler, 0x16, 0, target);
  }
}

ASSEMBLE(call) {
  u8 reg;
  as_operand *target_op;
  if (as_node_instruction_operand_count(instruction) == 1) {
    // Implicit use r31 as link register
    reg = 31;
    target_op = as_node_instruction_operand(instruction, 0);
  } else {
    CHECK_NUM_OPERANDS(2);
    target_op = as_node_instruction_operand(instruction, 1);
    as_operand *reg_op = as_node_instruction_operand(instruction, 0);
    CHECK_REGISTER(reg_op, 0);
    reg = (u8)as_operand_get_integer(reg_op);
  }
  if (as_operand_get_type(target_op) == NODE_OPERAND_TYPE_REGISTER_INDIRECT) {
    u8 target = (u8)as_operand_get_integer(target_op);
    return write_instruction(assembler, 0x17, reg, target);
  } else {
    if (as_operand_get_type(target_op) == NODE_OPERAND_TYPE_LABEL) {
      // Unresolved instruction; write a placeholder and add to the list
      u16 encoded = (0x1F << 10) | (reg << 5);
      // Set the operand to type label indirect, because even though
      // the user specified a label, it is used as an address for branch instructions
      as_operand_set_type(target_op, NODE_OPERAND_TYPE_LABEL_INDIRECT);
      return write_unresolved_instruction(assembler, instruction, encoded, 0,
                                          5, 1);
    } else if (as_operand_get_type(target_op) ==
               NODE_OPERAND_TYPE_INTEGER_INDIRECT) {
      long imm_value = as_operand_get_integer(target_op);
      if (imm_value < -32 || imm_value > 31) {
        report_instruction_error(instruction, "PC Relative value out of range");
        fprintf(stderr,
                "\tPC relative value %ld is out of range (must be -32 to 31)\n",
                imm_value);
        return false;
      }
      u8 imm = (u8)(imm_value & 0x3F);
      if (imm & 0x1) {
        report_instruction_error(
            instruction,
            "Immediate value must be even (word-aligned) for branch "
            "instructions");
        return false;
      }
      imm >>= 1; // Discard the low bit since it's always Zero
      return write_instruction(assembler, 0x1F, reg, imm);
    } else {
      report_instruction_error(
          instruction,
          "Call operand must be a label or an indirect register for branch "
          "instructions");
      return false;
    }
  }
}

DISASSEMBLE(call) {
  u8 opcode = (instruction >> 10) & 0x3F;
  u8 operand1 = (instruction >> 5) & 0x1F;
  u8 operand2 = instruction & 0x1F;
  if (opcode == 0x17) {
    if (operand1 == 31) {
      fprintf(out, "call [r%u] ; call r31, [r%u]\n", operand2, operand2);
      return;
    }
    fprintf(out, "call r%u, [r%u]\n", operand1, operand2);
  } else if (opcode == 0x1F) {
    i32 disp = (i32)operand2;
    if (disp & 0x10) {
      disp = ~(0x1F) | disp; // Sign extend
    }
    disp <<= 1; // Convert to byte offset
    fprintf(out, "call r%u, [%i] ; +/i PC\n", operand1, disp);
  } else {
    disassemble_unknown(assembler, instruction, out);
  }
}

bool write_byte_operand(as_assembler *assembler, as_operand *op) {
  if (as_operand_get_type(op) != NODE_OPERAND_TYPE_INTEGER) {
    fprintf(stderr, "Error: Operand is not an integer\n");
    return false;
  }
  long value = as_operand_get_integer(op);
  if (value < -128 || value > 255) {
    fprintf(stderr, "Error: Operand value %ld out of range for byte\n", value);
    return false;
  }
  u8 byte_value = (u8)(value & 0xFF);
  write_image(assembler, (char *)&byte_value, 1);
  return true;
}

DIRECTIVE(byte) {
  for (int i = 0; i < as_node_directive_argument_count(directive); i++) {
    as_operand *op = as_node_directive_argument(directive, i);
    if (as_operand_get_type(op) != NODE_OPERAND_TYPE_INTEGER) {
      fprintf(stderr, "Error: .byte directive operand %d is not an integer\n",
              i);
      return false;
    }
    if (!write_byte_operand(assembler, op)) {
      return false;
    }
  }
  return true;
}

DIRECTIVE(word) {
  for (int i = 0; i < as_node_directive_argument_count(directive); i++) {
    as_operand *op = as_node_directive_argument(directive, i);
    if (as_operand_get_type(op) != NODE_OPERAND_TYPE_INTEGER) {
      fprintf(stderr, "Error: .byte directive operand %d is not an integer\n",
              i);
      return false;
    }
    long value = as_operand_get_integer(op);
    if (value < -32767 || value > 65535) {
      fprintf(stderr,
              "Error: .byte directive operand %d value %ld out of range\n", i,
              value);
      return false;
    }
    u16 word_value = (u16)(value & 0xFFFF);
    word_value = htole16(word_value);
    write_image(assembler, (char *)&word_value, 2);
  }
  return true;
}

DIRECTIVE(dword) {
  for (int i = 0; i < as_node_directive_argument_count(directive); i++) {
    as_operand *op = as_node_directive_argument(directive, i);
    if (as_operand_get_type(op) == NODE_OPERAND_TYPE_INTEGER) {
      long value = as_operand_get_integer(op);
      u32 dword_value = (u32)(value & 0xFFFFFFFF);
      dword_value = htole32(dword_value);
      write_image(assembler, (char *)&dword_value, 4);
    } else if (as_operand_get_type(op) == NODE_OPERAND_TYPE_LABEL) {
      // Write a placeholder and add to the list of unresolved dwords
      u32 placeholder = 0;
      add_unresolved_dword(assembler, assembler->current_address,
                           as_operand_get_value(op));
      write_image(assembler, (char *)&placeholder, 4);
    } else {
      fprintf(stderr,
              "Error: .dword directive operand %d is not an integer or label\n",
              i);
      return false;
    }
  }
  return true;
}

DIRECTIVE(long) { return as_assemble_directive_dword(assembler, directive); }

DIRECTIVE(string) {
  for (int i = 0; i < as_node_directive_argument_count(directive); i++) {
    as_operand *op = as_node_directive_argument(directive, i);
    if (as_operand_get_type(op) == NODE_OPERAND_TYPE_INTEGER) {
      if (!write_byte_operand(assembler, op)) {
        return false;
      }
      continue;
    } else if (as_operand_get_type(op) != NODE_OPERAND_TYPE_STRING) {
      fprintf(stderr,
              "Error: .string directive operand %d is not a string literal\n",
              i);
      return false;
    }
    const char *str = as_operand_get_value(op);
    size_t len = strlen(str);
    write_image(assembler, str, len);
    // Null-terminate each string
    u8 null_byte = 0;
    write_image(assembler, (char *)&null_byte, 1);
  }
  return true;
}

DIRECTIVE(align) {
  if (as_node_directive_argument_count(directive) != 1) {
    fprintf(stderr, "Error: .align directive requires exactly one argument\n");
    return false;
  }
  as_operand *op = as_node_directive_argument(directive, 0);
  if (as_operand_get_type(op) != NODE_OPERAND_TYPE_INTEGER) {
    fprintf(stderr, "Error: .align directive argument is not an integer\n");
    return false;
  }
  long value = as_operand_get_integer(op);
  // Check that it's a power of two
  int bit_count = 0;
  for (int i = 0; i < 32; i++) {
    if (value & (1 << i)) {
      bit_count++;
    }
  }
  if (bit_count != 1) {
    fprintf(stderr,
            "Error: .align directive argument %ld is not a power of two\n",
            value);
    return false;
  }
  size_t align = value;
  size_t padding = (align - (assembler->current_address % align)) % align;
  advance_address(assembler, padding);
  return true;
}

DIRECTIVE(literal_table) {
  if (as_node_directive_argument_count(directive) == 0) {
    fprintf(stderr, "Error: .literal_table directive requires at least one "
                    "argument for space\n");
    return false;
  }
  as_operand *op = as_node_directive_argument(directive, 0);
  if (as_operand_get_type(op) != NODE_OPERAND_TYPE_INTEGER) {
    fprintf(stderr, "Error: .literal_table directive first argument is not "
                    "an integer\n");
    return false;
  }
  u32 size = (u32)as_operand_get_integer(op);
  if (size & 0x3) {
    fprintf(stderr, "Error: .literal_table directive size %u is not a multiple "
                    "of 4\n",
            size);
    return false;
  }
  add_literal_table(assembler, assembler->current_address, size);
  return true;
}

DIRECTIVE(space) {
  if (as_node_directive_argument_count(directive) != 1) {
    fprintf(stderr, "Error: .space directive requires exactly one argument\n");
    return false;
  }
  as_operand *op = as_node_directive_argument(directive, 0);
  if (as_operand_get_type(op) != NODE_OPERAND_TYPE_INTEGER) {
    fprintf(stderr, "Error: .space directive argument is not an integer\n");
    return false;
  }
  long value = as_operand_get_integer(op);
  if (value < 0) {
    fprintf(stderr, "Error: .space directive argument %ld is negative\n",
            value);
    return false;
  }
  advance_address(assembler, (size_t)value);
  return true;
}

DIRECTIVE(origin) {
  fprintf(
      stderr,
      "Warning: .org directive is not implemented. Everything should be PIC\n");
  return true;
}

// List of thing to do next:
// - Add a function for writing an unresolved instruction and add label
//   handlers for that
// - Implement the label resolution pass
// - Implement the directive handlers (e.g., .db, .dw, .dh, .org, .align,
// .string, etc.)
// - Add a directive for a local immedate table like with superh (e.g.,
// .lit?)
//   which probably requires its own unresolved instruction type handling
// - Make sure we can reference the disassembler cleanly from the emulator

static as_instruction_disassembler instruction_disassembler[64] = {
    MAP_DISASSEMBLER(0x00, ill),        // 0b000000
    MAP_DISASSEMBLER(0x01, reti),       // 0b000001
    MAP_DISASSEMBLER(0x02, load_store), // 0b000010
    MAP_DISASSEMBLER(0x03, load_store), // 0b000011
    MAP_DISASSEMBLER(0x04, load_store), // 0b000100
    MAP_DISASSEMBLER(0x05, load_store), // 0b000101
    MAP_DISASSEMBLER(0x06, load_store), // 0b000110
    MAP_DISASSEMBLER(0x07, load_store), // 0b000111
    MAP_DISASSEMBLER(0x08, load_store), // 0b001000
    MAP_DISASSEMBLER(0x09, load_store), // 0b001001
    MAP_DISASSEMBLER(0x0A, push),       // 0b001010
    MAP_DISASSEMBLER(0x0B, pop),        // 0b001011
    MAP_DISASSEMBLER(0x0C, movm),       // 0b001100
    MAP_DISASSEMBLER(0x0D, movm),       // 0b001101
    MAP_DISASSEMBLER(0x0E, syscall),    // 0b001110
    MAP_DISASSEMBLER(0x0F, syscall),    // 0b001111
    MAP_DISASSEMBLER(0x20, add),        // 0b100000
    MAP_DISASSEMBLER(0x21, sub),        // 0b100001
    MAP_DISASSEMBLER(0x22, and),        // 0b100010
    MAP_DISASSEMBLER(0x23, or),         // 0b100011
    MAP_DISASSEMBLER(0x24, xor),        // 0b100100
    MAP_DISASSEMBLER(0x25, not),        // 0b100101
    MAP_DISASSEMBLER(0x26, shl),        // 0b100110
    MAP_DISASSEMBLER(0x27, shr),        // 0b100111
    MAP_DISASSEMBLER(0x2A, and),        // 0b101010
    MAP_DISASSEMBLER(0x2B, mul),        // 0b101011
    MAP_DISASSEMBLER(0x2C, div),        // 0b101100
    MAP_DISASSEMBLER(0x2D, mov),        // 0b101101
    MAP_DISASSEMBLER(0x28, add),        // 0b101000
    MAP_DISASSEMBLER(0x29, sub),        // 0b101001
    MAP_DISASSEMBLER(0x2E, shl),        // 0b101110
    MAP_DISASSEMBLER(0x2F, shr),        // 0b101111
    MAP_DISASSEMBLER(0x10, bz),         // 0b010000
    MAP_DISASSEMBLER(0x11, bnz),        // 0b010001
    MAP_DISASSEMBLER(0x12, blt),        // 0b010010
    MAP_DISASSEMBLER(0x13, bgt),        // 0b010011
    MAP_DISASSEMBLER(0x14, ble),        // 0b010100
    MAP_DISASSEMBLER(0x15, bge),        // 0b010101
    MAP_DISASSEMBLER(0x16, jmp),        // 0b010110
    MAP_DISASSEMBLER(0x17, call),       // 0b010111
    MAP_DISASSEMBLER(0x18, bz),         // 0b011000
    MAP_DISASSEMBLER(0x19, bnz),        // 0b011001
    MAP_DISASSEMBLER(0x1A, blt),        // 0b011010
    MAP_DISASSEMBLER(0x1B, bgt),        // 0b011011
    MAP_DISASSEMBLER(0x1C, ble),        // 0b011100
    MAP_DISASSEMBLER(0x1D, bge),        // 0b011101
    MAP_DISASSEMBLER(0x1E, jmp),        // 0b011110
    MAP_DISASSEMBLER(0x1F, call),       // 0b011111
};

as_assembler *as_assembler_create() {
  as_assembler *assembler = (as_assembler *)malloc(sizeof(as_assembler));
  if (!assembler) {
    perror("Failed to allocate memory for assembler");
    return NULL;
  }
  assembler->labels = map_create();
  assembler->image_capacity = 8192; // Initial capacity
  assembler->image_size = 0;
  assembler->image = (unsigned char *)malloc(assembler->image_capacity);
  if (!assembler->image) {
    fprintf(stderr, "Failed to allocate memory for binary image\n");
    exit(1);
  }
  memset(assembler->image, 0, assembler->image_capacity);
  assembler->current_address = 0;
  assembler->unresolved_instructions = list_create();
  assembler->literal_tables = list_create();
  assembler->unresolved_dwords = list_create();
  // We have to create the maps for the handlers if they don't exist yet
  if (!directive_hamdlers) {
    directive_hamdlers = map_create3((map_kv_pair[]){
        MAP_DIRECTIVE(origin),
        MAP_DIRECTIVE(align),
        MAP_DIRECTIVE(byte),
        MAP_DIRECTIVE(word),
        MAP_DIRECTIVE(dword),
        MAP_DIRECTIVE(long),
        MAP_DIRECTIVE(string),
        MAP_DIRECTIVE(literal_table),
        MAP_DIRECTIVE(space),
        {NULL, NULL} // Mark the end of the array
    });
  }
  // Same for the instructin handlers
  if (!instruction_handlers) {
    instruction_handlers = map_create3((map_kv_pair[]){
        MAP_ASSEMBLER(ill),
        MAP_ASSEMBLER(reti),
        MAP_ASSEMBLER(ld),
        MAP_ASSEMBLER(st),
        MAP_ASSEMBLER(push),
        MAP_ASSEMBLER(pop),
        MAP_ASSEMBLER(movm),
        MAP_ASSEMBLER(syscall),
        MAP_ASSEMBLER(add),
        MAP_ASSEMBLER(sub),
        MAP_ASSEMBLER(and),
        MAP_ASSEMBLER(or),
        MAP_ASSEMBLER(xor),
        MAP_ASSEMBLER(not),
        MAP_ASSEMBLER(shl),
        MAP_ASSEMBLER(shr),
        MAP_ASSEMBLER(mul),
        MAP_ASSEMBLER(div),
        MAP_ASSEMBLER(mov),
        MAP_ASSEMBLER(bz),
        MAP_ASSEMBLER(bnz),
        MAP_ASSEMBLER(blt),
        MAP_ASSEMBLER(bgt),
        MAP_ASSEMBLER(ble),
        MAP_ASSEMBLER(bge),
        MAP_ASSEMBLER(jmp),
        MAP_ASSEMBLER(ret),
        MAP_ASSEMBLER(call),
        MAP_ASSEMBLER_ALIAS(ld.w, ldw),
        MAP_ASSEMBLER_ALIAS(st.w, stw),
        MAP_ASSEMBLER_ALIAS(ld.b, ldb),
        MAP_ASSEMBLER_ALIAS(st.b, stb),
        MAP_ASSEMBLER_ALIAS(ld.bs, ldbs),
        MAP_ASSEMBLER_ALIAS(ld.ws, ldws),

        {NULL, NULL} // Mark the end of the array
    });
  }
  return assembler;
}

void as_assembler_free(as_assembler *assembler) {
  if (assembler) {
    if (assembler->labels) {
      map_free(assembler->labels);
    }
    if (assembler->literal_tables) {
      list_free(assembler->literal_tables, true);
    }
    if (assembler->unresolved_instructions) {
      list_free(assembler->unresolved_instructions, true);
    }
    if (assembler->image) {
      free(assembler->image);
    }
    if (assembler->unresolved_dwords) {
      list_free(assembler->unresolved_dwords, true);
    }
    free(assembler);
  }
}

static bool resolve_instruction(as_assembler *assembler,
                                unresolved_instruction *instr) {
  as_node_instruction *instruction = instr->instruction;
  if (as_node_instruction_operand_count(instruction) <= instr->operand) {
    report_instruction_error(instruction, "Instruction has too few operands");
    return false;
  }
  as_operand *op = as_node_instruction_operand(instruction, instr->operand);
  if (as_operand_get_type(op) == NODE_OPERAND_TYPE_LABEL_INDIRECT) {
    bool found = false;
    bool error = false;
    const char *label = as_operand_get_value(op);
    int width = instr->width;
    i16 displacement = get_label_displacement(assembler, label, instr->address,
                                              &found, &error, width + instr->shift);
    if (error) {
      return false;
    }
    /*fprintf(stderr, "Debug: Resolving label '%s' for instruction at 0x%X, "
            "displacement %d, width %d, shift %d\n",
            label, instr->address, displacement, width, instr->shift);*/
    if (displacement & (instr->shift - 1)) {
      report_instruction_error(
          instruction,
          "Label '%s' address 0x%X is not aligned properly for instruction "
          "(displacement %d doesn't fit in %d bits with shift %d)",
          label, (i32)(instr->address + displacement), displacement, width,
          instr->shift);
      return false;
    }
    displacement >>= instr->shift; // Convert to word offset
    if (found) {
      u16 instruction_word = instr->encoded_inst;
      int mask = (1 << width) - 1;
      instruction_word |= (displacement & mask);
      instruction_word = htole16(instruction_word);
      memcpy(assembler->image + instr->address, &instruction_word, 2);
      return true;
    }
    return false;
  } else if (as_operand_get_type(op) == NODE_OPERAND_TYPE_INTEGER ||
             as_operand_get_type(op) == NODE_OPERAND_TYPE_LABEL) {
    long value;
    if (as_operand_get_type(op) == NODE_OPERAND_TYPE_LABEL) {
      map_kv_pair *kv = map_get2(assembler->labels, as_operand_get_value(op));
      if (!kv) {
        report_instruction_error(instruction, "Label '%s' not found",
                                 as_operand_get_value(op));
        return false;
      }
      value = (long)(uintptr_t)kv->value;
    } else {
      value = as_operand_get_integer(op);
    }
    int width = instr->width;
    int mask = (1 << width) - 1;
    if (value & ~mask) {
      // See if this is a load
      u16 inst = instr->encoded_inst;
      if (0xE000 == (inst & 0xE000)) {
        // Find the first literal table that can hold this value
        // TODO optimize this
        u32 instr_address = instr->address;
        for (size_t i = 0; i < list_count(assembler->literal_tables); i++) {
          literal_table_entry *table = list_get(assembler->literal_tables, i);
          if (table->ptr >= table->size) {
            /*fprintf(stderr,
                    "Literal table at address 0x%X is full, cannot use it\n",
                    table->address);*/
            // Table is full
            continue;
          }
          u32 next_literal_address = table->address + table->ptr;
          i32 displacement = next_literal_address - ((instr_address + 2) & 0xFFFFFFC);
          if (displacement & 0x3) {
            fprintf(stderr,
                    "Literal table at address 0x%X is not word-aligned, cannot use "
                    "it\n",
                    next_literal_address);
            // Not word-aligned
            return false;
          }
          displacement >>= 2; // Convert to dword offset
          i32 extra = displacement & ~mask;
          if (extra != 0x0 && extra != ~mask) {
            // Doesn't fit in the displacement field
            fprintf(stderr,
                    "Literal at address 0x%X is too far from instruction at "
                    "0x%X (displacement %d doesn't fit in %d bits)\n",
                    next_literal_address, instr_address, displacement, width);
            continue;
          }
          table->ptr += 4; // We use 4 bytes per literal
          // Write the literal at this address
          u32 lit = htole32((u32)value);
          memcpy(assembler->image + next_literal_address, &lit, 4);
          // Now write the instruction
          u16 instruction_word = instr->encoded_inst;
          instruction_word |= (displacement & mask);
          instruction_word = htole16(instruction_word);
          memcpy(assembler->image + instr->address, &instruction_word, 2);
          return true;
        }
        report_instruction_error(
            instruction,
            "No available literal tables can hold the immediate value");
        return false;
      }
      report_instruction_error(
          instruction, "Immediate value too large to fit in instruction field");
    } else {
      u16 instruction_word = instr->encoded_inst;
      instruction_word |= (value & mask);
      instruction_word = htole16(instruction_word);
      memcpy(assembler->image + instr->address, &instruction_word, 2);
      return true;
    }
    return false;
  }
  report_instruction_error(
      instruction, "Unresolved operand is %s, expected label or integer",
      as_operand_type_to_string(as_operand_get_type(op)));
  return false;
}

static void instruction_mnemonic(as_node_instruction *inst, char *mnemonic) {
  const char *orig = as_node_instruction_mnemonic(inst);
  size_t size = 64;
  size_t len = strlen(orig);
  if (len >= size) {
    len = size - 1;
  }
  for (size_t i = 0; i < len; i++) {
    mnemonic[i] = tolower((unsigned char)orig[i]);
  }
  mnemonic[len] = '\0';
}

bool as_assembler_assemble2(as_assembler *assembler, FILE *in, FILE *out) {
  as_parser *parser = as_parser_create(in);
  if (!parser) {
    return false;
  }
  as_node *node;
  bool success = true;
  // First pass: handle labels and calculate addresses
  while ((node = as_parser_next(parser))) {
    as_node_type type = as_node_get_type(node);
    switch (type) {
    case NODE_TYPE_DIRECTIVE: {
      as_node_directive *directive = as_node_as_directive(node);
      if (directive) {
        const char *name = as_node_directive_name(directive);
        char name_lcase[64];
        for (size_t i = 0; i < sizeof(name_lcase) - 1 && name[i]; i++) {
          name_lcase[i] = tolower((unsigned char)name[i]);
          name_lcase[i + 1] = '\0';
        }
        as_directive_handler handler =
            (as_directive_handler)map_get(directive_hamdlers, name_lcase);
        if (handler) {
          if (!handler(assembler, directive)) {
            fprintf(stderr, "Error handling directive '%s' at line %d\n",
                    name_lcase, as_node_get_line(node));
            success = false;
          }
        } else {
          fprintf(stderr, "Unknown directive '%s' at line %d\n", name_lcase,
                  as_node_get_line(node));
          success = false;
        }
      }
    } break;
    case NODE_TYPE_LABEL: {
      as_node_label *label = as_node_as_label(node);
      if (label) {
        const char *name = as_node_label_name(label);
        if (map_get(assembler->labels, name)) {
          fprintf(stderr, "Error: Duplicate label '%s' at line %d\n", name,
                  as_node_get_line(node));
          success = false;
        } else {
          // Map the label to the current address
          fprintf(stderr, "0x%08X: %s\n", assembler->current_address,
                  name);
          if (!map_set(assembler->labels, name,
                       (void *)(uintptr_t)assembler->current_address)) {
            fprintf(stderr, "Error: Failed to set label '%s' at line %d\n",
                    name, as_node_get_line(node));
            success = false;
          }
        }
      }
    } break;
    case NODE_TYPE_INSTRUCTION: {
      as_node_instruction *instruction = as_node_as_instruction(node);
      if (instruction) {
        char mnemonic_lcase[64];
        instruction_mnemonic(instruction, mnemonic_lcase);
        as_instruction_handler handler = (as_instruction_handler)map_get(
            instruction_handlers, mnemonic_lcase);
        if (handler) {
          if (!handler(assembler, instruction)) {
            fprintf(stderr, "Line %d: Error handling instruction '%s'\n",
                    as_node_get_line(node), mnemonic_lcase);
            success = false;
          }
        } else {
          fprintf(stderr, "Line %d: Unknown instruction '%s'\n",
                  as_node_get_line(node), mnemonic_lcase);
          success = false;
        }
      }
    } break;
    default:
      fprintf(stderr, "Line %d: Unknown node type\n", as_node_get_line(node));
      success = false;
      break;
    }
    as_node_free(node);
    if (!success) {
      break;
    }
  }
  if (as_parser_error(parser)) {
    fprintf(stderr, "Parsing error occurred\n");
    success = false;
  }
  as_parser_destroy(parser);
  if (success) {
    // Now we go through the unresolved instructions and try to resolve them
    for (size_t i = 0; i < list_count(assembler->unresolved_instructions);
         i++) {
      unresolved_instruction *instr =
          list_get(assembler->unresolved_instructions, i);
      if (!resolve_instruction(assembler, instr)) {
        as_node_instruction *instruction = instr->instruction;
        as_node *node = as_node_base(instruction);
        char mnemonic_lcase[64];
        instruction_mnemonic(instruction, mnemonic_lcase);
        fprintf(stderr, "Line %d: Error handling instruction '%s'\n",
                as_node_get_line(node), mnemonic_lcase);
        success = false;
        break;
      }
    }
  }
  // Free all the unresolved nodes
  for (size_t i = 0; i < list_count(assembler->unresolved_instructions); i++) {
    unresolved_instruction *instr =
        list_get(assembler->unresolved_instructions, i);
    as_node_instruction *instruction = instr->instruction;
    as_node *node = as_node_base(instruction);
    as_node_free(node);
  }
  if (success) {
    // Now we go through the unresolved dwords and try to resolve them
    for (size_t i = 0; i < list_count(assembler->unresolved_dwords); i++) {
      unresolved_dword_entry *udw = list_get(assembler->unresolved_dwords, i);
      u32 address = udw->address;
      map_kv_pair *pair = map_get2(assembler->labels, udw->label);
      if (!pair) {
        fprintf(stderr,
                "Error: Undefined label '%s' for .dword at address "
                "0x%04X\n",
                udw->label, address);
        success = false;
        break;
      }
      u32 label_address = (u32)(uintptr_t)pair->value;
      u32 value = htole32(label_address);
      memcpy(assembler->image + address, &value, 4);
    }
  }
  list_clear(assembler->unresolved_dwords, true);
  if (success) {
    size_t written = fwrite(assembler->image, 1, assembler->image_size, out);
    if (written != assembler->image_size) {
      fprintf(stderr, "Failed to write complete binary image to output file\n");
      success = false;
    }
  }
  assembler->image_size = 0;
  assembler->current_address = 0;
  list_clear(assembler->unresolved_instructions, true);
  list_clear(assembler->literal_tables, true);
  map_clear(assembler->labels, false);
  return success;
}

bool as_assembler_assemble(as_assembler *assembler, const char *source_file,
                           const char *output_file) {
  FILE *source = fopen(source_file, "r");
  if (!source) {
    perror("Failed to open source file");
    return false;
  }
  FILE *out = fopen(output_file, "wb");
  if (!out) {
    perror("Failed to open output file");
    fclose(source);
    return false;
  }
  bool success = as_assembler_assemble2(assembler, source, out);
  fclose(source);
  fclose(out);
  return success;
}

bool as_assembler_disassemble2(as_assembler *assembler, FILE *in, FILE *out) {
  bool success = true;
  // Read the entire binary file into memory
  fseek(in, 0, SEEK_END);
  long file_size = ftell(in);
  fseek(in, 0, SEEK_SET);
  bool odd_ending = (file_size % 2) != 0;
  unsigned char *buffer =
      (unsigned char *)malloc(file_size + (odd_ending ? 1 : 0));
  if (!buffer) {
    fprintf(stderr, "Failed to allocate memory for binary file\n");
    fclose(in);
    fclose(out);
    return false;
  }
  size_t read = fread(buffer, 1, file_size, in);
  if (read != file_size) {
    fprintf(stderr, "Failed to read complete binary file\n");
    free(buffer);
    fclose(in);
    fclose(out);
    return false;
  }
  // Disassemble each 16-bit word
  for (size_t offset = 0; offset < file_size; offset += 2) {
    // If we have an odd byte at the end, we just dissemble it as a byte
    if (odd_ending && offset == file_size - 1) {
      fprintf(out, ".byte 0x%02X\n", buffer[offset]);
      break;
    }
    u16 instruction = *(u16 *)(buffer + offset);
    instruction = le16toh(instruction); // Ensure little-endian
    u8 opcode = (instruction >> 10) & 0x3F;
    as_instruction_disassembler disassembler = instruction_disassembler[opcode];
    // Output the binary and hex
    /*fprintf(out, "; 0x%04lX: ", offset);
    fprintf(out, " 0b");
    for (int i = 0; i < 16; i++) {
      fputc((instruction & (1 << (15 - i))) ? '1' : '0', out);
    }
    fprintf(out, " 0x%04X\n", instruction); */
    if (disassembler) {
      disassembler(assembler, instruction, out);
    } else {
      if (0xC000 == (instruction & 0xC000)) {
        as_disassemble_load_store(assembler, instruction, out);
        continue;
      }
      disassemble_unknown(assembler, instruction, out);
    }
  }
  free(buffer);
  return success;
}

bool as_assembler_disassemble(as_assembler *assembler, const char *binary_file,
                              const char *output_file) {
  FILE *in = fopen(binary_file, "rb");
  if (!in) {
    perror("Failed to open binary file");
    return false;
  }
  FILE *out = fopen(output_file, "w");
  if (!out) {
    perror("Failed to open output file");
    fclose(in);
    return false;
  }
  bool success = as_assembler_disassemble2(assembler, in, out);
  fclose(in);
  fclose(out);
  return success;
}

bool as_assembler_self_test(as_assembler *assembler) {
  bool success = true;
  // We try to assemble and disassemble every possible 16-bit word. Invalid
  // instructions should round-trip to .word directives correctly.
  u16 inst = 0;
  do {
    char *in;
    size_t in_size;
    char *out;
    size_t out_size;
    FILE *mem_in = open_memstream(&in, &in_size);
    FILE *mem_out = open_memstream(&out, &out_size);
    // Write the instruction to a memory buffer
    u16 le_inst = htole16(inst);
    // Assemble it
    // We use memory streams to avoid file I/O
    fwrite(&le_inst, 1, 2, mem_in);
    fseek(mem_in, 0, SEEK_SET);
    fflush(mem_in);
    bool ok = as_assembler_disassemble2(assembler, mem_in, mem_out);
    if (!ok) {
      fprintf(stderr, "Disassembly failed for instruction 0x%04X\n", inst);
      return false;
    }
    fflush(mem_out);
    // Now read back the disassembled text and re-assemble It
    fseek(mem_out, 0, SEEK_SET);
    fseek(mem_in, 0, SEEK_SET);
    if (!as_assembler_assemble2(assembler, mem_out, mem_in)) {
      fprintf(stderr, "Re-assembly failed for instruction 0x%04X\n", inst);
      // Print the assembly text for debugging
      fseek(mem_out, 0, SEEK_SET);
      char line[256];
      while (fgets(line, sizeof(line), mem_out)) {
        fputs(line, stderr);
      }
      success = false;
      goto done;
    }
    fflush(mem_in);
    // Read back the re-assembled instruction
    fseek(mem_in, 0, SEEK_SET);
    u16 reassembled;
    size_t read = fread(&reassembled, 1, 2, mem_in);
    assert(read == 2);
    reassembled = le16toh(reassembled);
    if (reassembled != inst) {
      fprintf(stderr, "mem_in size: %zu, mem_out size: %zu\n", in_size,
              out_size);
      fprintf(stderr, "mem_in contents:\n");
      for (size_t i = 0; i < in_size; i++) {
        fprintf(stderr, "%02X ", (unsigned char)in[i]);
      }
      fprintf(stderr,
              "Round-trip mismatch for instruction 0x%04X: got 0x%04X\n", inst,
              reassembled);
      // Print the assembly text for debugging
      fseek(mem_out, 0, SEEK_SET);
      char line[256];
      while (fgets(line, sizeof(line), mem_out)) {
        fputs(line, stderr);
      }
      fprintf(stderr, "\n");
      success = false;
    }
  done:
    fclose(mem_in);
    fclose(mem_out);
    free(in);
    free(out);
    in_size = 0;
    out_size = 0;
    if (!success) {
      break;
    }
    inst++;
  } while (inst != 0);
  return success;
}
