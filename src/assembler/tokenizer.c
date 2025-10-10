/**
 * tokenizer.c
 *
 * Tokenizer for the dsRISC assembler.
 */

#include "tokenizer.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <assert.h>

struct as_tokenizer {
  FILE* source;
  int line;
  int col;
  char buffer[1024];
};

const char* as_tokenizer_get_value(as_tokenizer* tokenizer)
{
  return tokenizer->buffer;
}

int as_tokenizer_get_line(as_tokenizer* tokenizer)
{
  return tokenizer->line;
}

int as_tokenizer_get_col(as_tokenizer* tokenizer)
{
  return tokenizer->col;
}

as_tokenizer* as_tokenizer_create(FILE* source)
{
  as_tokenizer* tokenizer = (as_tokenizer*)malloc(sizeof(as_tokenizer));
  if (!tokenizer) {
    perror("Failed to allocate memory for tokenizer");
    return NULL;
  }
  tokenizer->source = source;
  tokenizer->line = 1;
  return tokenizer;
}

void as_tokenizer_destroy(as_tokenizer* tokenizer)
{
  if (tokenizer) {
    free(tokenizer);
  }
}

enum as_token_type as_tokenizer_next(as_tokenizer* tokenizer)
{
  // TODO clean this up
  memset(tokenizer->buffer, 0, sizeof(tokenizer->buffer));
  enum {
    STATE_DEFAULT,
    STATE_IDENTIFIER,
    STATE_DECIMAL,
    STATE_HEX,
    STATE_BIN,
    STATE_STRING,
    STATE_COMMENT,
  } token_state
      = STATE_DEFAULT;
  int ptr = 0;
  for (;;) {
    int c = fgetc(tokenizer->source);
    if (c == '\n') {
      tokenizer->col = 0;
    } else {
      tokenizer->col++;
    }
    tokenizer->buffer[ptr++] = c;
    switch (token_state) {
    case STATE_DEFAULT: {
      switch (c) {
      case EOF:
        return TOKEN_EOF;
      case ' ':
      case '\r':
      case '\t':
        // Ignore whitespace
        ptr = 0;
        continue;
      case '\n':
        tokenizer->line++;
        return TOKEN_EOL;
      case '[':
        return TOKEN_LEFT_BRACKET;
      case ']':
        return TOKEN_RIGHT_BRACKET;
      default:
        // Start of a new token, determine its type
        if ((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || c == '_') {
          token_state = STATE_IDENTIFIER;
        } else if ((c >= '0' && c <= '9') || c == '-') {
          bool int_neg = false;
          if (c == '-') {
            int_neg = true;
            c = fgetc(tokenizer->source);
          }
          // Check for hex prefix
          int next_c = fgetc(tokenizer->source);
          if (c == '0' && next_c == 'x') {
            token_state = STATE_HEX;
            ptr = 0;
            if (int_neg) {
              tokenizer->buffer[ptr++] = '-';
            }
          } else if (c == '0' && next_c == 'b') {
            token_state = STATE_BIN;
            ptr = 0;
            if (int_neg) {
              tokenizer->buffer[ptr++] = '-';
            }
          } else {
            ptr = 0;
            if (int_neg) {
              tokenizer->buffer[ptr++] = '-';
            }
            ungetc(next_c, tokenizer->source);
            ungetc(c, tokenizer->source);
            token_state = STATE_DECIMAL;
          }
        } else if (c == '"') {
          token_state = STATE_STRING;
          ptr = 0; // Reset pointer to start of string content
        } else if (c == ';') {
          token_state = STATE_COMMENT;
        } else if (c == '.') {
          return TOKEN_PERIOD;
        } else if (c == ',') {
          return TOKEN_COMMA;
        } else if (c == ':') {
          return TOKEN_COLON;
        } else {
          fprintf(stderr, "Unexpected character '%c' at line %d\n", c, tokenizer->line);
          return false;
        }
      }
      break;
    case STATE_IDENTIFIER: {
      if ((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '_') {
        // Continue reading identifier
        continue;
      } else {
        // End of identifier
        tokenizer->buffer[ptr - 1] = '\0';
        ungetc(c, tokenizer->source); // Put back the character that ended the identifier
        return TOKEN_IDENTIFIER;
      }
    } break;
    case STATE_DECIMAL: {
      if (c >= '0' && c <= '9') {
        // Continue reading number
        continue;
      } else {
        // End of number
        tokenizer->buffer[ptr-1] = '\0';
        ungetc(c, tokenizer->source); // Put back the character that ended the number
        return TOKEN_DECIMAL;
      }
    } break;
    case STATE_HEX: {
      if ((c >= '0' && c <= '9') || (c >= 'a' && c <= 'f') || (c >= 'A' && c <= 'F')) {
        // Continue reading hex number
        continue;
      } else {
        // End of hex number
        tokenizer->buffer[ptr - 1] = '\0';
        ungetc(c, tokenizer->source); // Put back the character that ended the hex number
        return TOKEN_HEX;
      }
    } break;
    case STATE_BIN: {
      if (c == '0' || c == '1') {
        // Continue reading binary number
        continue;
      } else {
        // End of binary number
        tokenizer->buffer[ptr - 1] = '\0';
        ungetc(c, tokenizer->source); // Put back the character that ended the binary number
        return TOKEN_BIN;
      }
    } break;
    case STATE_STRING: {
      if (c == '"') {
        // End of string
        tokenizer->buffer[ptr - 1] = '\0';
        return TOKEN_STRING;
      } else if (c == EOF || c == '\n') {
        fprintf(stderr, "Unterminated string at line %d\n", tokenizer->line);
        return false;
      } else if (c == '\\') {
        // Handle escape sequences
        int next_c = fgetc(tokenizer->source);
        if (next_c == 'n') {
          tokenizer->buffer[ptr - 1] = '\n';
        } else if (next_c == 't') {
          tokenizer->buffer[ptr - 1] = '\t';
        } else if (next_c == '"') {
          tokenizer->buffer[ptr - 1] = '"';
        } else if (next_c == '\\') {
          tokenizer->buffer[ptr - 1] = '\\';
        } else {
          fprintf(stderr, "Unknown escape sequence \\%c at line %d\n", next_c, tokenizer->line);
          return TOKEN_UNKNOWN;
        }
      } else {
        // Continue reading string
        continue;
      }
    } break;
    case STATE_COMMENT: {
      if (c == '\n' || c == EOF) {
        // End of comment
        ungetc(c, tokenizer->source); // Put back the newline or EOF
        ptr = 0;
        token_state = STATE_DEFAULT;
        continue;
      } else {
        // Continue reading comment
        continue;
      }
    } break;
    }
    }
  }
  return false; // Should never reach here
}



