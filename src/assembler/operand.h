#pragma once

#include <stdio.h>
#include <stdlib.h>
#include <string.h>


typedef struct as_operand as_operand;

typedef enum {
  NODE_OPERAND_TYPE_UNKNOWN,
  NODE_OPERAND_TYPE_REGISTER,
  NODE_OPERAND_TYPE_INTEGER,
  NODE_OPERAND_TYPE_REGISTER_INDIRECT,
  NODE_OPERAND_TYPE_INTEGER_INDIRECT,
  NODE_OPERAND_TYPE_LABEL,
  NODE_OPERAND_TYPE_LABEL_INDIRECT,
  NODE_OPERAND_TYPE_STRING,
} as_operand_type;

const char* as_operand_type_to_string(as_operand_type type);

as_operand_type as_operand_get_type(as_operand *operand);
void as_operand_set_type(as_operand *operand, as_operand_type type);
/*
 * This returns the string value of the operand, if it's a register it will be like "r1", if it's an integer it will be like "42", etc
 */
const char *as_operand_get_value(as_operand *operand);

/* This returns the numeric value, if the operand is a register then it
 * refers to the register number, if it's an integer it refers to the integer value, etc
 * For other types the result is undefined
 */
long as_operand_get_integer(as_operand *operand);

as_operand* as_operand_create(as_operand_type type, const char* value);

as_operand* as_operand_create2(as_operand_type type, const char* value, long int_val);

void as_operand_free(as_operand* operand);



