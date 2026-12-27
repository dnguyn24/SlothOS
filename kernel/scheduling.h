#ifndef _SCHEDULING_H
#define _SCHEDULING_H

#include "proc.h"

struct proc* pick_next(void);
[[noreturn]] void resume(struct proc* p);
[[noreturn]] void scheduler();
[[noreturn]] void yield(void);
[[noreturn]] void handle_yield(context_t* ctx);
void block(void* chan);
void wakeup(void* chan);

#endif