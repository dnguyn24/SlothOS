#include "compositor.h"
#include "console.h"
#include "debug.h"
#include "drivers/sd.h"
#include "drivers/timer.h"
#include "elf.h"
#include "fs/path.h"
#include "memlayout.h"
#include "printf.h"
#include "proc.h"
#include "scheduling.h"
#include "userprogs.h"
#include "utils.h"

const char* boot_programs[] = {"idle", "sterm"};

void init(void) {
  sd_start_interrupts();
  for (uint64 i = 0; i < sizeof(boot_programs) / sizeof(boot_programs[0]);
       i++) {
    struct proginfo* prog = find_program(boot_programs[i]);

    if (prog == 0) {
      panic("init: no program called '%s'", boot_programs[i]);
      return;
    }

    struct proc* p = allocproc(boot_programs[i]);

    if (p == 0) {
      panic("init: no free process slot");
      return;
    }

    if (load_elf((struct elf_header*)prog->elf_start, p) != 0) {
      proc_close_file(p);
      p->state = UNUSED;

      if (i == 0) {
        panic("init: could not load idle");
        return;
      }
      printf("init: could not load %s\r\n", boot_programs[i]);
      continue;
    }

    int err = path_lookup(nullptr, "/", &p->working_dir);
    if (err < 0 && err != -ENOENT) {
      panic("root lookup failed (%d)", err);
    }
    p->state = RUNNABLE;
  }
}
