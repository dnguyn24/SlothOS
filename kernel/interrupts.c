#include "interrupts.h"

#include "aarch64.h"
#include "compositor.h"
#include "console.h"
#include "context.h"
#include "debug.h"
#include "drivers/sd.h"
#include "drivers/timer.h"
#include "drivers/uart.h"
#include "exceptions.h"
#include "printf.h"
#include "proc.h"
#include "scheduling.h"
#include "syscall.h"
#include "utils.h"
#include "vm/fault.h"

void exception_init(void* table_addr) {
  asm volatile(
      "msr vbar_el1, %0\n"
      "isb\n"
      :
      : "r"(table_addr)
      : "memory");
}

void handle_exception(context_t* context) {
  uint64 esr;
  uint64 elr;
  uint64 far;

  asm volatile(
      "mrs %0, esr_el1\n"
      "mrs %1, elr_el1\n"
      "mrs %2, far_el1\n"
      : "=r"(esr), "=r"(elr), "=r"(far));

  struct fault f;
  if (fault_decode(esr, elr, &f)) {
    fault_print(&f);
    panic("Page fault in kernel");
    return;
  }

  uint64 ec = (esr >> ESR_EL1_EC_OFFSET) & ESR_EL1_EC_MASK;

  printf("ESR_EL1: 0x%lx\r\n", esr);
  printf("Class: 0x%lx\r\n", ec);
  printf("ELR_EL1: 0x%lx\r\n", elr);
  printf("FAR_EL1: 0x%lx\r\n", far);
  printf("SPSR_EL1: 0x%lx\r\n", context->spsr_el1);

  panic("Unhandled synchronous exception\r\n");
}

void enable_interrupt_controller(void) {
  // Enable the ARM generic timer for core 0 by setting bit 1 of
  // the CORE0_TIMER_IRQ_CTRL register.
  mmio_write32(CORE0_TIMER_IRQ_CTRL, (0b1 << 1));
  mmio_write32(ENABLE_IRQS_2, 1U << 25);
}

void handle_interrupt(context_t* trapframe) {
  CHECK((trapframe->spsr_el1 & SPSR_M_MASK) == SPSR_EL0t);
  current_process->context = trapframe;

  uint32 source = mmio_read32(CORE0_INTERRUPT_SOURCE);

  uint32 check = CORE0_TIMER_IRQ | (1U << 8);

  if (source == 0 || (source & ~check) != 0) {
    panic("Unhandled interrupt source: 0x%x\r\n", source);
  }

  if (source & (1U << 8)) {
    uint32 pending = mmio_read32(IRQ_PENDING_2);

    if (pending == 0 || (pending & ~(SD_IRQ | UART_IRQ))) {
      panic("Unhandled interrupt source: 0x%x\r\n", pending);
    }
    if (pending & UART_IRQ) {
      uart_interrupt();
    }

    if (pending & SD_IRQ) {
      sd_interrupt();
    }
  }

  if (source & CORE0_TIMER_IRQ) {
    timer_interrupt();
  }

  // Resume the interrupted process if the timer callback returns.
  restore_context(trapframe);
}

void enable_interrupts(void) {
  asm volatile("msr DAIFCLR, #2" ::: "memory");
}

unsigned long disable_interrupts(void) {
  unsigned long flags;

  asm volatile(
      "mrs %0, DAIF\n"
      "msr DAIFSET, #2\n"
      : "=r"(flags)
      :
      : "memory");

  return flags;
}

void restore_interrupts(unsigned long flags) {
  asm volatile("msr DAIF, %0" : : "r"(flags) : "memory");
}

void timer_callback(void) {
  static uint64 next_quantum = QUANTUM_TICKS;
  uint64 ticks = timer_get_ticks();

  if (ticks >= next_quantum) {
    next_quantum = ticks - ticks % QUANTUM_TICKS + QUANTUM_TICKS;
    yield();
  }
}

static const char* exception_class_name(unsigned int ec) {
  switch (ec) {
    case 0x00:
      return "Unknown/undefined instruction";
    case 0x01:
      return "Trapped WFI/WFE";
    case 0x0E:
      return "Illegal execution state";
    case 0x15:
      return "System call";
    case 0x18:
      return "Trapped system register access";
    case 0x20:
      return "Instruction abort from lower EL";
    case 0x21:
      return "Instruction abort at current EL";
    case 0x22:
      return "PC alignment fault";
    case 0x24:
      return "Data abort from lower EL";
    case 0x25:
      return "Data abort at current EL";
    case 0x26:
      return "SP alignment fault";
    case 0x3C:
      return "Breakpoint";
    default:
      return "Unrecognized exception";
  }
}

void handle_el0_sync(context_t* ctx) {
  uint64 esr;
  uint64 elr;
  uint64 far;

  asm volatile(
      "mrs %0, esr_el1\n"
      "mrs %1, elr_el1\n"
      "mrs %2, far_el1\n"
      : "=r"(esr), "=r"(elr), "=r"(far));

  struct fault f;
  if (fault_decode(esr, elr, &f)) {
    printf("[kernel] killed pid %d (%s): ", current_process->pid,
           current_process->name);
    fault_print(&f);
    proc_exit(-1);
  }

  unsigned int ec = (esr >> 26) & 0x3F;

  if (ec == 0x15) {
    unsigned int call_num = esr & 0xFFFF;
    handle_syscall(ctx, call_num);
    return;
  }

  printf("ESR_EL1: 0x%lx\r\n", esr);
  printf("SPSR_EL1: 0x%lx\r\n", ctx->spsr_el1);
  printf("[kernel] killed pid %d (%s): EC 0x%x (%s), ELR 0x%lx",
         current_process->pid, current_process->name, ec,
         exception_class_name(ec), (unsigned long)elr);

  if (ec >= 0x20 && ec <= 0x25) {
    printf(", FAR_EL1=0x%lx", (unsigned long)far);
  }
  printf("\n");

  proc_exit(-1);
}