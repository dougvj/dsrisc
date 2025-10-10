#include "operand.h"
#include <stdio.h>
#include <stdbool.h>
#include "list.h"

struct as_operand {
  long int_val;
  as_operand_type type;
  char val[];
};

const char* as_operand_type_to_string(as_operand_type type) {
  switch (type) {
  case NODE_OPERAND_TYPE_UNKNOWN:
    return "UNKNOWN";
  case NODE_OPERAND_TYPE_REGISTER:
    return "REGISTER";
  case NODE_OPERAND_TYPE_INTEGER:
    return "INTEGER";
  case NODE_OPERAND_TYPE_REGISTER_INDIRECT:
    return "INTEGER_INDIRECT";
  case NODE_OPERAND_TYPE_INTEGER_INDIRECT:
    return "REGISTER_INDIRECT";
  case NODE_OPERAND_TYPE_LABEL:
    return "LABEL";
  case NODE_OPERAND_TYPE_STRING:
    return "STRING";
  case NODE_OPERAND_TYPE_LABEL_INDIRECT:
    return "LABEL_INDIRECT";
  default:
    return "INVALID_OPERAND_TYPE";
  }
}

as_operand_type as_operand_get_type(as_operand *operand) {
  return operand->type;
}

void as_operand_set_type(as_operand *operand, as_operand_type type) {
  operand->type = type;
}

const char *as_operand_get_value(as_operand *operand) {
  return operand->val;
}

long as_operand_get_integer(as_operand *operand) {
  return operand->int_val;
}

as_operand* as_operand_create(as_operand_type type, const char* value) {
  return as_operand_create2(type, value, -1);
}

as_operand* as_operand_create2(as_operand_type type, const char* value, long int_val) {
  size_t val_len = strlen(value);
  as_operand* operand = (as_operand*)malloc(sizeof(as_operand) + val_len + 1);
  if (!operand) {
    perror("Failed to allocate memory for operand");
    return NULL;
  }
  operand->type = type;
  operand->int_val = int_val;
  strcpy(operand->val, value);
  return operand;
}

void as_operand_free(as_operand* operand) {
  if (operand) {
    free(operand);
  }
}




