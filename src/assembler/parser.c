#include "parser.h"
#include "operand.h"
#include "tokenizer.h"
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "list.h"

struct as_parser {
  as_tokenizer *tokenizer;
  bool error;
};

struct as_node_instruction {
  char *mnemonic;
  list *operands;
};

struct as_node_directive {
  char *name;
  list *arguments;
};

struct as_node_label {
  char *name;
};

struct as_node {
  as_node_type type;
  int ref_count;
  int line;
  union {
    as_node_instruction instruction;
    as_node_directive directive;
    as_node_label label;
  } data;
};

void as_node_free(as_node *node) {
  if (!node) {
    return;
  }
  node->ref_count--;
  if (node->ref_count > 0) {
    return;
  }
  switch (node->type) {
  case NODE_TYPE_INSTRUCTION:
    free(node->data.instruction.mnemonic);
    list_free(node->data.instruction.operands, true);
    break;
  case NODE_TYPE_DIRECTIVE:
    free(node->data.directive.name);
    list_free(node->data.directive.arguments, true);
    break;
  case NODE_TYPE_LABEL:
    free(node->data.label.name);
    break;
  default:
    break;
  }
  free(node);
}

static as_node *as_node_create(as_node_type type) {
  as_node *node = (as_node *)malloc(sizeof(as_node));
  if (!node) {
    perror("Failed to allocate memory for node");
    return NULL;
  }
  node->type = type;
  node->line = 0;
  node->ref_count = 1;
  memset(&node->data, 0, sizeof(node->data));
  return node;
}

void as_node_ref(as_node *node) {
  if (node) {
    node->ref_count++;
  }
}
// Unix kernel magic macro
#define offsetof(type, member) ((size_t) &((type *)0)->member)

as_node* as_node_base(void* n) {
  size_t offset = offsetof(as_node, data);
  return (as_node *)((char *)n - offset);
}

as_parser *as_parser_create(FILE* source) {
  as_parser *parser = (as_parser *)malloc(sizeof(as_parser));
  if (!parser) {
    perror("Failed to allocate memory for parser");
    return NULL;
  }
  parser->tokenizer = as_tokenizer_create(source);
  if (!parser->tokenizer) {
    free(parser);
    return NULL;
  }
  parser->error = false;
  return parser;
}

void as_parser_destroy(as_parser *parser) {
  if (parser) {
    if (parser->tokenizer) {
      as_tokenizer_destroy(parser->tokenizer);
    }
    free(parser);
  }
}

bool as_parser_error(as_parser *parser) { return parser->error; }

as_node_type as_node_get_type(as_node *node) { return node->type; }

struct as_node_instruction *as_node_as_instruction(as_node *node) {
  if (node->type != NODE_TYPE_INSTRUCTION) {
    return NULL;
  }
  return &node->data.instruction;
}

static as_node *as_node_instruction_create(const char *mnemonic, int line) {
  as_node *node = as_node_create(NODE_TYPE_INSTRUCTION);
  if (!node)
    return NULL;
  node->line = line;
  node->data.instruction.mnemonic = strdup(mnemonic);
  node->data.instruction.operands = list_create();
  return node;
}

const char *as_node_instruction_mnemonic(as_node_instruction *instr) {
  return instr->mnemonic;
}

int as_node_instruction_operand_count(as_node_instruction *instr) {
  return list_count(instr->operands);
}

as_operand *as_node_instruction_operand(as_node_instruction *instr, int index) {
  return list_get(instr->operands, index);
}

struct as_node_directive *as_node_as_directive(as_node *node) {
  if (node->type != NODE_TYPE_DIRECTIVE) {
    return NULL;
  }
  return &node->data.directive;
}

const char *as_node_directive_name(as_node_directive *directive) {
  return directive->name;
}

int as_node_directive_argument_count(as_node_directive *directive) {
  return list_count(directive->arguments);
}

as_operand *as_node_directive_argument(as_node_directive *directive,
                                       int index) {
  return list_get(directive->arguments, index);
}

int as_node_get_line(as_node *node) { return node->line; }

as_node_label *as_node_as_label(as_node *node) {
  if (node->type != NODE_TYPE_LABEL) {
    return NULL;
  }
  return &node->data.label;
}

static as_node *as_node_label_create(const char *name, int line) {
  as_node *node = as_node_create(NODE_TYPE_LABEL);
  if (!node)
    return NULL;
  node->line = line;
  node->data.label.name = strdup(name);
  return node;
}

const char *as_node_label_name(as_node_label *label) { return label->name; }

const char *as_node_type_to_string(as_node_type type) {
  switch (type) {
  case NODE_TYPE_UNKNOWN:
    return "UNKNOWN";
  case NODE_TYPE_INSTRUCTION:
    return "INSTRUCTION";
  case NODE_TYPE_DIRECTIVE:
    return "DIRECTIVE";
  case NODE_TYPE_LABEL:
    return "LABEL";
  default:
    return "INVALID_NODE_TYPE";
  }
}

static long parse_int(enum as_token_type t, const char *value, bool *err) {
  *err = false;
  char *endptr;
  long int_val = 0;
  switch (t) {
  case TOKEN_DECIMAL:
    int_val = strtol(value, &endptr, 10);
    if (*endptr != '\0') {
      *err = true;
    }
    break;
  case TOKEN_HEX:
    int_val = strtol(value, &endptr, 16);
    if (*endptr != '\0') {
      *err = true;
    }
    break;
  case TOKEN_BIN:
    int_val = strtol(value, &endptr, 2);
    if (*endptr != '\0') {
      *err = true;
    }
    break;
  default:
    return -1;
  }
  return int_val;
}

as_node *as_node_directive_create(const char *name, int line) {
  as_node *node = as_node_create(NODE_TYPE_DIRECTIVE);
  if (!node)
    return NULL;
  node->line = line;
  node->data.directive.name = strdup(name);
  node->data.directive.arguments = list_create();
  return node;
}

as_node *as_parser_next(as_parser *parser) {
  if (parser->error) {
    return NULL;
  }
  enum as_token_type token;
  as_node *node = NULL;
  // Free previous node resources
  enum {
    STATE_START,
    STATE_IDENTIFIER,
    STATE_IDENTIFIER_CONCAT,
    STATE_INSTRUCTION,
    STATE_INSTRUCTION_INDIRECT,
    STATE_EXPECT_RIGHT_BRACKET,
    STATE_EXPECT_COMMA_OR_EOL,
    STATE_DIRECTIVE,
    STATE_DIRECTIVE_ARGUMENT,
  } parse_state,
      return_parse_state;
  parse_state = STATE_START;
  return_parse_state = STATE_START;
  char *last_value = NULL;
  while ((token = as_tokenizer_next(parser->tokenizer))) {
    const char *tok = as_tokenizer_get_value(parser->tokenizer);
    int line = as_tokenizer_get_line(parser->tokenizer);
    /*fprintf(stderr, "Token: %s (Value: '%s', Line: %d, State: %d)\n",
           as_token_type_to_string(token), tok, line, parse_state);*/
token_reprocess:
    switch (parse_state) {
    case STATE_START:
      switch (token) {
      case TOKEN_IDENTIFIER:
        // Could be an instruction or a label
        parse_state = STATE_IDENTIFIER;
        last_value = strdup(as_tokenizer_get_value(parser->tokenizer));
        break;
      case TOKEN_PERIOD:
        parse_state = STATE_DIRECTIVE;
        break;
      case TOKEN_EOL:
        // Ignore empty lines
        break;
      case TOKEN_EOF:
        return NULL;
      default:
        printf("Unexpected token in start state: %s\n",
               as_token_type_to_string(token));
        goto token_error;
      }
      break;
    case STATE_IDENTIFIER_CONCAT:
    case STATE_IDENTIFIER:
      switch (token) {
      case TOKEN_COLON:
        node = as_node_label_create(last_value, line);
        free(last_value);
        last_value = NULL;
        return node;
        break;
      case TOKEN_IDENTIFIER:
        if (parse_state == STATE_IDENTIFIER_CONCAT) {
          last_value = realloc(last_value, strlen(last_value) + strlen(tok) + 1);
          assert(last_value != NULL);
          strcat(last_value, tok);
          parse_state = STATE_IDENTIFIER;
          break;
        }
      case TOKEN_DECIMAL:
      case TOKEN_HEX:
      case TOKEN_LEFT_BRACKET:
      case TOKEN_EOL:
        // It's an instruction
        parse_state = STATE_INSTRUCTION;
        assert(node == NULL);
        node = as_node_instruction_create(last_value, line);
        free(last_value);
        last_value = NULL;
        goto token_reprocess;
        break;
      case TOKEN_PERIOD:
        // Part of the instruction mnemonic, ie "ld.w"
        last_value = realloc(last_value, strlen(last_value) + strlen(tok) + 2);
        assert(last_value != NULL);
        strcat(last_value, ".");
        parse_state = STATE_IDENTIFIER_CONCAT;
        break;
      default:
        printf("Unexpected token in identifier state: %s\n",
               as_token_type_to_string(token));
        goto token_error;
        break;
      } break;
    case STATE_INSTRUCTION:
      switch (token) {
      case TOKEN_IDENTIFIER: {
        // It's an operand, could be a register or a label reference
        as_operand *operand;
        if (tok[0] == 'r') {
          int reg_num = atoi(tok + 1);
          operand =
              as_operand_create2(NODE_OPERAND_TYPE_REGISTER, tok, reg_num);
        } else if (strcmp(tok, "sp") == 0) {
          operand = as_operand_create2(NODE_OPERAND_TYPE_REGISTER, tok, 30);
        } else if (strcmp(tok, "lr") == 0) {
          operand = as_operand_create2(NODE_OPERAND_TYPE_REGISTER, tok, 31);
        } else {
          // Must be a label reference
          operand = as_operand_create(NODE_OPERAND_TYPE_LABEL, tok);
        }
        list_add(node->data.instruction.operands, operand);
        parse_state = STATE_EXPECT_COMMA_OR_EOL;
        return_parse_state = STATE_INSTRUCTION;
      } break;
      case TOKEN_HEX:
      case TOKEN_BIN:
      case TOKEN_DECIMAL: {
        bool err;
        long int_value = parse_int(token, tok, &err);
        if (err) {
          goto token_error;
        }
        as_operand *int_operand =
            as_operand_create2(NODE_OPERAND_TYPE_INTEGER, tok, int_value);
        list_add(node->data.instruction.operands, int_operand);
        parse_state = STATE_EXPECT_COMMA_OR_EOL;
      } break;
      case TOKEN_LEFT_BRACKET:
        parse_state = STATE_INSTRUCTION_INDIRECT;
        break;
      case TOKEN_COMMA:
        goto token_error;
        break;
      case TOKEN_EOL:
        // We are done with this node
        return node;
        break;
      default:
        fprintf(stderr, "Unexpected token in instruction state: %s\n",
               as_token_type_to_string(token));
        fprintf(stderr, "Token value: '%s'\n", tok);
        fprintf(stderr, "Line: %d\n", line);
        fprintf(stderr, "Parser state: %d\n", parse_state);
        goto token_error;
      }
      break;
    case STATE_INSTRUCTION_INDIRECT:
      if (token == TOKEN_IDENTIFIER) {
        if (tok[0] == 'r') {
        int reg_num = atoi(tok + 1);
        as_operand *reg_operand =
            as_operand_create2(NODE_OPERAND_TYPE_REGISTER_INDIRECT, tok, reg_num);
        list_add(node->data.instruction.operands, reg_operand);
        } else {
          // Must be a label reference
          as_operand *label_operand =
              as_operand_create(NODE_OPERAND_TYPE_LABEL_INDIRECT, tok);
          list_add(node->data.instruction.operands, label_operand);
        }
        parse_state = STATE_EXPECT_RIGHT_BRACKET;
        break;
      } else if (token == TOKEN_HEX || token == TOKEN_DECIMAL || token == TOKEN_BIN) {
        as_operand_type op_type = NODE_OPERAND_TYPE_INTEGER_INDIRECT;
        bool err;
        long int_value = parse_int(token, tok, &err);
        if (err) {
          fprintf(stderr, "Error parsing integer indirect value '%s'\n", tok);
          goto token_error;
        }
        as_operand *int_operand =
            as_operand_create2(op_type, tok, int_value);
        list_add(node->data.instruction.operands, int_operand);
        parse_state = STATE_EXPECT_RIGHT_BRACKET;
        break;
      } else {
        fprintf(stderr, "Unexpected token in instruction indirect state: %s\n",
               as_token_type_to_string(token));
        goto token_error;
      }
    case STATE_EXPECT_RIGHT_BRACKET:
      if (token != TOKEN_RIGHT_BRACKET) {
        goto token_error;
      }
      parse_state = STATE_EXPECT_COMMA_OR_EOL;
      return_parse_state = STATE_INSTRUCTION;
      break;
    case STATE_EXPECT_COMMA_OR_EOL:
      switch (token) {
      case TOKEN_COMMA:
        parse_state = return_parse_state;
        break;
      case TOKEN_EOL:
        // We are done with this node
        return node;
      default:
        goto token_error;
      }
      break;
    case STATE_DIRECTIVE:
      if (token != TOKEN_IDENTIFIER) {
        goto token_error;
      }
      node = as_node_directive_create(tok, line);
      parse_state = STATE_DIRECTIVE_ARGUMENT;
      break;
    case STATE_DIRECTIVE_ARGUMENT: {
      as_operand *arg_operand;
      switch (token) {
      case TOKEN_IDENTIFIER:
        arg_operand = as_operand_create(NODE_OPERAND_TYPE_LABEL, tok);
        break;
      case TOKEN_DECIMAL:
      case TOKEN_BIN:
      case TOKEN_HEX: {
        bool err;
        long int_value = parse_int(token, tok, &err);
        if (err) {
          goto token_error;
        }
        arg_operand =
            as_operand_create2(NODE_OPERAND_TYPE_INTEGER, tok, int_value);
      } break;
      case TOKEN_STRING:
        arg_operand = as_operand_create(NODE_OPERAND_TYPE_STRING, tok);
        break;
      default:
        goto token_error;
      }
      list_add(node->data.directive.arguments, arg_operand);
      parse_state = STATE_EXPECT_COMMA_OR_EOL;
      return_parse_state = STATE_DIRECTIVE_ARGUMENT;
    }
    }
  }
token_error:
  fprintf(stderr, "Unexpected token of type %s at line %d (parser state %d)\n",
          as_token_type_to_string(token),
          as_tokenizer_get_line(parser->tokenizer),
          parse_state);
  parser->error = true;
  free(last_value);
  if (node) {
    as_node_free(node);
  }
  return NULL;
}
