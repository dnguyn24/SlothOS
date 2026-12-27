#ifndef TIMER_H
#define TIMER_H

#include "types.h"

#define TIMER_HZ 600UL
#define REFRESH_TICKS 10UL
#define QUANTUM_TICKS 6UL

uint64 timer_get_ms(void);

typedef struct {
  unsigned long ticks;
  unsigned long hz;
} clock_info_t;

void timer_init(void (*callback)(void));
void timer_set(uint64 interval_ticks);
void timer_interrupt(void);

uint64 timer_get_ticks(void);
void timer_get_clock(clock_info_t* out);
#endif