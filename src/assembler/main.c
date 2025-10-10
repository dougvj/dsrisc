#include "assembler.h"
#include "parser.h"
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>

bool test_parser(as_parser *parser) {
  as_node *node;
  for (;;) {
    node = as_parser_next(parser);
    if (!node) {
      if (as_parser_error(parser)) {
        fprintf(stderr, "Parsing error occurred\n");
        as_parser_destroy(parser);
        return false;
      }
      break; // End of file
    }
    printf("Node Type: %s (Line %d)\n",
           as_node_type_to_string(as_node_get_type(node)),
           as_node_get_line(node));
    switch (as_node_get_type(node)) {
    case NODE_TYPE_INSTRUCTION: {
      as_node_instruction *instr = as_node_as_instruction(node);
      if (instr) {
        printf("  Instruction: %s\n", as_node_instruction_mnemonic(instr));
        int op_count = as_node_instruction_operand_count(instr);
        for (int i = 0; i < op_count; i++) {
          as_operand *op = as_node_instruction_operand(instr, i);
          if (op) {
            printf("    Operand %d: Type=%s, Value=%s, IntValue=%ld\n", i,
                   as_operand_type_to_string(as_operand_get_type(op)),
                   as_operand_get_value(op), as_operand_get_integer(op));
          }
        }
      }
      break;
    }
    case NODE_TYPE_DIRECTIVE: {
      as_node_directive *dir = as_node_as_directive(node);
      if (dir) {
        printf("  Directive: %s\n", as_node_directive_name(dir));
        int arg_count = as_node_directive_argument_count(dir);
        for (int i = 0; i < arg_count; i++) {
          as_operand *arg = as_node_directive_argument(dir, i);
          if (arg) {
            printf("    Argument %d: Type=%d, Value=%s, IntValue=%ld\n", i,
                   as_operand_get_type(arg), as_operand_get_value(arg),
                   as_operand_get_integer(arg));
          }
        }
      }
      break;
    }
    case NODE_TYPE_LABEL: {
      as_node_label *label = as_node_as_label(node);
      if (label) {
        printf("  Label: %s\n", as_node_label_name(label));
      }
      break;
    }
    default:
      printf("  Unknown node type\n");
      break;
    }
    as_node_free(node);
  }
  return true;
}

void print_usage_and_exit(const char *prog_name) {
  fprintf(stderr, "Usage: %s [options] <source file>\n", prog_name);
  fprintf(stderr, "Options:\n");
  fprintf(stderr,
          "  -t, --test           Run in test mode (parse and print AST)\n");
  fprintf(
      stderr,
      "  -o, --output <file>  Specify output binary file (default: a.bin)\n");
  exit(1);
}

int main(int argc, char *argv[]) {
  if (argc == 1) {
    print_usage_and_exit(argv[0]);
  }
  int status = 1;
  // File argument
  int farg = -1;
  bool test_mode = false;
  const char *output_file = NULL;
  bool disassembler_mode = false; // Future feature
  for (int i = 1; i < argc; i++) {
    if (argv[i][0] == '-') {
      if (strcmp(argv[i], "--test") == 0 || strcmp(argv[i], "-t") == 0) {
        test_mode = true;
      } else if (strcmp(argv[i], "--output") == 0 ||
                 strcmp(argv[i], "-o") == 0) {
        if (i + 1 >= argc) {
          fprintf(stderr, "Error: --output requires a file argument\n");
          return 1;
        }
        if (i + 1 == argc) {
          fprintf(stderr, "Error: No output file specified\n");
          return 1;
        }
        output_file = argv[i + 1];
        if (output_file[0] == '-') {
          fprintf(stderr, "Error: Invalid output file: %s\n", output_file);
          return 1;
        }
        i++;
      } else if (strcmp(argv[i], "--help") == 0 || strcmp(argv[i], "-h") == 0) {
        print_usage_and_exit(argv[0]);
      } else if (strcmp(argv[i], "--disassemble") == 0 ||
                 strcmp(argv[i], "-d") == 0) {
        disassembler_mode = true;
      } else {
        fprintf(stderr, "Unknown option: %s\n", argv[i]);
        return 1;
      }
    } else {
      if (farg == -1) {
        farg = i;
      } else {
        fprintf(stderr, "Notice: Multiple source files specified: %s and %s\n",
                argv[farg], argv[i]);
        return 1;
      }
    }
  }
  if (!output_file) {
    output_file = "a.bin";
  }
  //fprintf(stderr, "Output file: %s\n", output_file);
  as_assembler *assembler = as_assembler_create();
  if (!assembler) {
    return 1;
  }
  if (test_mode) {
    if (!as_assembler_self_test(assembler)) {
      fprintf(stderr, "Self test failed\n");
      goto fail;
    }
  } else {
    if (disassembler_mode) {
      if (!as_assembler_disassemble(assembler, argv[farg], output_file)) {
        fprintf(stderr, "Disassembly failed\n");
        goto fail;
      }
    } else {
      if (!as_assembler_assemble(assembler, argv[farg], output_file)) {
        fprintf(stderr, "Assembly failed\n");
        goto fail;
      }
    }
    status = 0;
  }
  fail:
as_assembler_free(assembler);
  return status;
}
