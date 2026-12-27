#ifndef CONTEXT_H
#define CONTEXT_H

#include "types.h"

typedef struct context_t {
  uint64 fp;
  uint64 lr;
  uint64 x[29];
  uint64 elr_el1;
  uint64 spsr_el1;
  uint64 sp_el0;
} context_t;

void yield_entry(void);
[[noreturn]] void restore_context(context_t* c);

#endif