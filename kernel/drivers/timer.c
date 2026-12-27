#include "timer.h"

#include "compositor.h"
#include "utils.h"

#define TIMER_ENABLE (1UL << 0)
#define TIMER_IMASK (1UL << 1)

static uint64 period_ticks;
static uint64 next_deadline;
static volatile uint64 timer_ticks;
static void (*tick_callback)(void);

static uint64 counter_now(void) {
  uint64 count;

  __asm__ volatile(
      "isb\n"
      "mrs %0, CNTPCT_EL0"
      : "=r"(count));

  return count;
}

static void arm_deadline(void) {
  __asm__ volatile(
      "msr CNTP_CVAL_EL0, %0\n"
      "isb"
      :
      : "r"(next_deadline)
      : "memory");
}

void timer_set(uint64 interval_ticks) {
  if (interval_ticks == 0) {
    panic("Invalid timer interval\r\n");
  }

  next_deadline = counter_now() + interval_ticks;
  arm_deadline();
}

void timer_init(void (*callback)(void)) {
  uint64 frequency;

  __asm__ volatile("mrs %0, CNTFRQ_EL0" : "=r"(frequency));

  frequency &= 0xffffffffUL;

  if (!callback || frequency < TIMER_HZ) {
    panic("Invalid timer setup\r\n");
  }

  uint64 control = TIMER_IMASK;

  __asm__ volatile(
      "msr CNTP_CTL_EL0, %0\n"
      "isb"
      :
      : "r"(control)
      : "memory");

  period_ticks = frequency / TIMER_HZ;
  timer_ticks = 0;
  tick_callback = callback;

  timer_set(period_ticks);

  control = TIMER_ENABLE;

  __asm__ volatile(
      "msr CNTP_CTL_EL0, %0\n"
      "isb"
      :
      : "r"(control)
      : "memory");
}
static void advance_deadline(void) {
  uint64 now = counter_now();

  if (next_deadline <= now) {
    uint64 elapsed = (now - next_deadline) / period_ticks + 1;
    next_deadline += elapsed * period_ticks;
    timer_ticks += elapsed;
  }
}

void timer_interrupt(void) {
  if (!tick_callback || !period_ticks) {
    panic("Timer interrupt before initialization\r\n");
  }

  advance_deadline();
  compositor_tick();
  advance_deadline();  // Account for time spent copying.
  arm_deadline();      // Arm a future deadline before scheduling.
  tick_callback();
}

uint64 timer_get_ticks(void) {
  return timer_ticks;
}

uint64 timer_get_ms(void) {
  uint64 ticks = timer_get_ticks();

  // Multiply before dividing the fractional-second portion.
  return (ticks / TIMER_HZ) * 1000UL + ((ticks % TIMER_HZ) * 1000UL) / TIMER_HZ;
}

void timer_get_clock(clock_info_t* out) {
  if (out) {
    out->ticks = timer_get_ticks();
    out->hz = TIMER_HZ;
  }
}