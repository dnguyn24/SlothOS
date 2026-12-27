#ifndef _DRIVERS_UART_H
#define _DRIVERS_UART_H

#include "memlayout.h"
#include "types.h"

// PL011 UART (p. 175ff, §13; note errata)
#define UART_BASE (PERIPHERALS_BASE + 0x201000)
#define UART_DR (UART_BASE + 0x0)  // data register
#define UART_FR (UART_BASE + 0x18)
#define UART_IBRD (UART_BASE + 0x24)
#define UART_FBRD (UART_BASE + 0x28)
#define UART_LCRH (UART_BASE + 0x2c)
#define UART_CR (UART_BASE + 0x30)
#define UART_IMSC (UART_BASE + 0x38)
#define UART_ICR (UART_BASE + 0x44)
#define UART_IFLS (UART_BASE + 0x34)
#define UART_MIS (UART_BASE + 0x40)

#define UART_RXI (1U << 4)
#define UART_RTI (1U << 6)
#define UART_FR_RXFE (1U << 4)
void uart_init(void);
void uart_send(char c);
void uart_send_string(const char* s);
void uart_interrupt(void);
#endif  // _DRIVERS_UART_H
