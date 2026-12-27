#include "scheduling.h"

#include "debug.h"
#include "interrupts.h"
#include "utils.h"
#include "vm/mmu_macros.h"
#include "vm/mmu_switch.h"

struct proc* pick_next(void) {
  int curr_index = current_process - processes;
  for (int i = 1; i <= NPROC; i++) {
    int index = (curr_index + i) % NPROC;

    if (index != 0 && processes[index].state == RUNNABLE) {
      CHECK(&processes[index] != current_process || i == NPROC);
      return &processes[index];
    }
  }
  CHECK(processes[0].state == RUNNABLE);
  return &processes[0];
}

[[noreturn]] void resume(struct proc* p) {
  current_process = p;
  p->state = RUNNING;
  mmu_switch_pagetable(mmu_ptr_to_pa(p->pagetable));
  restore_context(p->context);
}

[[noreturn]] void scheduler() {
  resume(pick_next());
}

[[noreturn]] void yield(void) {
  if (current_process->state != BLOCKED) {
    current_process->state = RUNNABLE;
  }
  scheduler();
}

[[noreturn]] void handle_yield(context_t* ctx) {
  current_process->context = ctx;
  yield();
}

void block(void* chan) {
  disable_interrupts();
  CHECK(current_process->state == RUNNING);
  current_process->blocked_on = chan;
  current_process->state = BLOCKED;
  yield_entry();
}

void wakeup(void* chan) {
  for (int i = 0; i < NPROC; i++) {
    struct proc* p = &processes[i];

    if (p->state == BLOCKED && p->blocked_on == chan) {
      p->state = RUNNABLE;
      p->blocked_on = 0;
    }
  }
}
