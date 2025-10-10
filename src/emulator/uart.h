#pragma once
#include "types.h"
#include "emulator.h"
#include <stdio.h>

typedef struct uart uart;

uart* uart_create(FILE* out);
bool uart_install(uart* u, emulator* emu, u32 address);
bool uart_write(uart* u, u8 byte);
void uart_free(uart* u);


