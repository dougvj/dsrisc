#include "uart.h"

typedef struct uart {
  FILE* out;
  u8 rx_buf_head;
  u8 rx_buf_tail;
  u8 rx_buffer[256];
} uart;

uart* uart_create(FILE* out) {
  uart* u = (uart*)malloc(sizeof(uart));
  if (!u) {
    return NULL;
  }
  u->out = out ? out : stdout;
  return u;
}

static bool _uart_read(emulator* emu, u32 address, u32* value, void* _uart) {
  uart* u = (uart*)_uart;
  switch (address & 0xFFF) {
    case 0x00: { // Data register
      *value = u->rx_buffer[u->rx_buf_tail];
      u->rx_buf_tail = (u->rx_buf_tail + 1) % sizeof(u->rx_buffer);
      return true;
    }
    case 0x04: { // Status register
      // Bit 0: Data available to read
      // Query the FILE stream to see if data is available
      *value = (u->rx_buf_head != u->rx_buf_tail) ? 1 : 0;
      return true;
    }
    default:
      *value = 0xFF;
      return true;
  }
}

static bool _uart_write(emulator* emu, u32 address, u32 value, void* _uart) {
  uart* u = (uart*)_uart;
  switch (address & 0xFFF) {
    case 0x00: { // Data register
      fputc((int)(value & 0xFF), u->out);
      return true;
    }
    default:
      return true; //discard writes to other registers for now
  }
}

bool uart_write(uart* u, u8 byte) {
  if (((u->rx_buf_head + 1) % sizeof(u->rx_buffer)) == u->rx_buf_tail) {
    // Buffer full, drop the byte
    return false;
  }
  u->rx_buffer[u->rx_buf_head] = byte;
  u->rx_buf_head = (u->rx_buf_head + 1) % sizeof(u->rx_buffer);
  return true;
}

bool uart_install(uart* u, emulator* emu, u32 address) {
  return emulator_register_region_handler(emu, "UART", address, 0x10,
                                         _uart_read, _uart_write, u, NULL);
}

void uart_free(uart* u) {
  if (!u) return;
  free(u);
}

