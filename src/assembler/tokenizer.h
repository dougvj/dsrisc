#pragma once
#include <stdio.h>
#include <stdbool.h>

enum as_token_type {
    TOKEN_UNKNOWN,
    TOKEN_EOF,
    TOKEN_IDENTIFIER,
    TOKEN_PERIOD,
    TOKEN_COMMA,
    TOKEN_COLON,
    TOKEN_DECIMAL,
    TOKEN_HEX,
    TOKEN_BIN,
    TOKEN_STRING,
    TOKEN_EOL,
    TOKEN_LEFT_BRACKET,
    TOKEN_RIGHT_BRACKET,
    // Add more token types as needed
};

static const char as_token_type_names[][20] = {
    "UNKNOWN",
    "EOF",
    "IDENTIFIER",
    "PERIOD",
    "COMMA",
    "COLON",
    "DECIMAL",
    "HEX",
    "BIN",
    "STRING",
    "EOL",
    "LEFT_BRACKET",
    "RIGHT_BRACKET",
    // Add more token type names as needed
};

static const char* as_token_type_to_string(enum as_token_type type) {
    if (type < 0 || type >= sizeof(as_token_type_names) / sizeof(as_token_type_names[0])) {
        return "INVALID_TOKEN_TYPE";
    }
    return as_token_type_names[type];
}

typedef struct as_tokenizer as_tokenizer;

as_tokenizer* as_tokenizer_create(FILE* source);

void as_tokenizer_destroy(as_tokenizer* tokenizer);

enum as_token_type as_tokenizer_next(as_tokenizer* tokenizer);

const char* as_tokenizer_get_value(as_tokenizer* tokenizer);
int as_tokenizer_get_line(as_tokenizer* tokenizer);
int as_tokenizer_get_col(as_tokenizer* tokenizer);

