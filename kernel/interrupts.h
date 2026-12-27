#ifndef _INTERRUPTS_H
#define _INTERRUPTS_H

#include "context.h"
#include "memlayout.h"

// Add any necessary definitions here.

#define CORE0_TIMER_IRQ_CTRL (ARM_LOCAL_PERIPHERALS_BASE + 0x40)
#define CORE0_INTERRUPT_SOURCE (ARM_LOCAL_PERIPHERALS_BASE + 0x60)
#define CORE0_TIMER_IRQ (1U << 1)

#define ARM_INTERRUPT_BASE (PERIPHERALS_BASE + 0xB000)
#define IRQ_PENDING_2 (ARM_INTERRUPT_BASE + 0x208)
#define ENABLE_IRQS_2 (ARM_INTERRUPT_BASE + 0x214)
#define UART_IRQ (1U << 25)

// Declare public functions like `handle_interrupt` and `enable_interrupts`
// here!
void exception_init(void* table_addr);
void handle_exception(context_t* context);

void enable_interrupt_controller(void);
void handle_interrupt(context_t* trapframe);

void enable_interrupts(void);
unsigned long disable_interrupts(void);
void restore_interrupts(unsigned long flags);
void timer_callback(void);
void handle_el0_sync(context_t* ctx);
#endif  // _INTERRUPTS_H
