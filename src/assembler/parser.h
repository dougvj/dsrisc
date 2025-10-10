#pragma once
#include "operand.h"

typedef struct as_parser as_parser;

as_parser *as_parser_create(FILE* source);

void as_parser_destroy(as_parser *parser);

typedef struct as_node as_node;

void as_node_free(as_node *node);

typedef enum {
  NODE_TYPE_UNKNOWN,
  NODE_TYPE_INSTRUCTION,
  NODE_TYPE_DIRECTIVE,
  NODE_TYPE_LABEL,
  // Add more node types as needed
} as_node_type;


as_node_type as_node_get_type(as_node *node);

int as_node_get_line(as_node *node);

typedef struct as_node_instruction as_node_instruction;

as_node_instruction *as_node_as_instruction(as_node *node);


void as_node_ref(as_node* node);
// must be a subtype of
as_node* as_node_base(void* node);
const char *as_node_instruction_mnemonic(as_node_instruction *instr);

int as_node_instruction_operand_count(as_node_instruction *instr);

as_operand *as_node_instruction_operand(as_node_instruction *instr,
                                             int index);

typedef struct as_node_directive as_node_directive;

as_node_directive *as_node_as_directive(as_node *node);

const char *as_node_directive_name(as_node_directive *directive);

int as_node_directive_argument_count(as_node_directive *directive);

as_operand *as_node_directive_argument(as_node_directive *directive,
                                             int index);

typedef struct as_node_label as_node_label;

as_node_label *as_node_as_label(as_node *node);

const char *as_node_label_name(as_node_label *label);

const char *as_node_type_to_string(as_node_type type);

as_node *as_parser_next(as_parser *parser);

bool as_parser_error(as_parser *parser);
