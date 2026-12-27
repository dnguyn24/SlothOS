#include "uart.h"

#include "console.h"
#include "gpio.h"
#include "memlayout.h"
#include "printf.h"
#include "types.h"
#include "utils.h"

void uart_init() {
  gpio_init();

  mmio_write32(UART_CR, 0);       // disables UART
  mmio_write32(UART_IBRD, 2500);  // UART baud rate
  mmio_write32(UART_FBRD, 0);     // fractional part
  mmio_write32(UART_LCRH,
               (0b1 << 4) | (0b11 << 5));  // Bit 4 enables FIFO (buffering);
                                           // Bits 5:6 configure 8-bit mode
  mmio_write32(UART_CR,
               0b1 | (0b1 << 8) | (0b1 << 9) |
                   (0b1 << 15));  // bit 0 enables UART, bit 8 enables transmit
                                  // (TXE), bit 9 enables receive (RXE)

  mmio_write32(UART_IMSC, mmio_read32(UART_IMSC) | UART_RXI | UART_RTI);
}

void uart_send(char c) {
  // Wait until uart transmit FIFO has space
  while (true) {
    // bit 5 of UART_FR indicates TX FIFO full (TXFF) so wait until zero
    if (!(mmio_read32(UART_FR) & (1 << 5))) {
      break;
    }
  }
  mmio_write32(UART_DR, c);
}

void uart_send_string(const char* s) {
  for (uint32 i = 0; s[i] != '\0'; i++) {
    uart_send((char)s[i]);
  }
}

void uart_interrupt(void) {
  mmio_write32(UART_ICR, UART_RXI | UART_RTI);

  while (!(mmio_read32(UART_FR) & UART_FR_RXFE)) {
    uint8 c = (uint8)(mmio_read32(UART_DR) & 0xFF);
    console_handle_input(c);
  }
}