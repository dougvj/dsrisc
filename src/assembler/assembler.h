#pragma once
#include <stdlib.h>
#include <stdbool.h>
#include <stdio.h>

typedef struct as_assembler as_assembler;
as_assembler* as_assembler_create();
void as_assembler_free(as_assembler* a);
bool as_assembler_assemble(as_assembler* a, const char* source_file, const char* output_file);
bool as_assembler_assemble2(as_assembler* a, FILE* in, FILE* out);
bool as_assembler_disassemble(as_assembler* a, const char* binary_file, const char* output_file);
bool as_assembler_disassemble2(as_assembler* a, FILE* in, FILE* out);
bool as_assembler_self_test(as_assembler* a);
