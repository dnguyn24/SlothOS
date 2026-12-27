#include "proc.h"

#include "console.h"
#include "debug.h"
#include "interrupts.h"
#include "limits.h"
#include "printf.h"
#include "scheduling.h"
#include "utils.h"
#include "vm/mmu_init.h"
#include "vm/mmu_macros.h"
#include "vm/mmu_switch.h"

struct proc processes[NPROC];
struct proc* current_process;

struct proc* allocproc(const char* name) {
  for (int i = 0; i < NPROC; i++) {
    if (processes[i].state == UNUSED) {
      struct proc* p = &processes[i];
      p->state = USED;
      p->pid = i;
      p->stack = nullptr;
      ringbuf_init(&p->input_buf);
      p->focused_proc = false;
      p->window = (struct window){0};
      p->canvas = 0;
      p->canvas_pixels = 0;
      p->using_vsync = false;
      p->kernel_stack = (void*)KSTACKS_BASE + (i + 1) * KSTACKS_SIZE;
      CHECK(((uintptr_t)p->kernel_stack & 0xF) == 0);
      p->parent_pid = -1;
      p->exit_status = 0;
      p->blocked_on = 0;
      p->context = 0;
      p->entry = 0;
      p->load = 0;
      p->pagetable = nullptr;
      p->working_dir = nullptr;

      for (int j = 0; j < MAX_NUM_FDS; j++) {
        p->files[j] = 0;
      }
      p->files[0] = &console_file;
      p->files[1] = &console_file;
      console_file.ref_count += 2;

      int j = 0;
      while (j < PROCNAME_MAXLEN - 1 && name[j] != '\0') {
        p->name[j] = name[j];
        j++;
      }
      p->name[j] = '\0';

      return p;
    }
  }

  return 0;
}

void print_process_table(void) {
  printf("\r\nProcess table:\r\n");

  for (int i = 0; i < NPROC; i++) {
    struct proc* p = &processes[i];

    if (p->state == UNUSED) {
      continue;
    }

    const char* state;
    switch (p->state) {
      case USED:
        state = "USED";
        break;
      case RUNNABLE:
        state = "RUNNABLE";
        break;
      case RUNNING:
        state = "RUNNING";
        break;
      default:
        panic("Unknown process state %u", (unsigned int)p->state);
        return;
    }

    printf("pid %d  \"%s\"  load 0x%p  entry 0x%p  %s\r\n", p->pid, p->name,
           (uintptr_t)p->load, (uintptr_t)p->entry, state);

    if (p->canvas) {
      // Read kernel-owned records rather than shared canvas fields.
      printf(
          "    window (%u, %u) %u x %u"
          "  canvas 0x%p  pixels 0x%p\r\n",
          p->window.x, p->window.y, p->window.width, p->window.height,
          (uintptr_t)p->canvas, (uintptr_t)p->canvas_pixels);
    } else {
      printf("    window: none\r\n");
    }
  }
}

int proc_get_info(proc_info_t* out, int capacity) {
  if (!out || capacity <= 0) {
    return 0;
  }

  if (capacity > NPROC) {
    capacity = NPROC;
  }

  unsigned long flags = disable_interrupts();
  int count = 0;

  for (int i = 0; i < NPROC && count < capacity; i++) {
    const struct proc* p = &processes[i];

    if (p->state == UNUSED) {
      continue;
    }

    out[count].pid = p->pid;

    switch (p->state) {
      case USED:
        out[count].state = PROC_INFO_USED;
        break;
      case RUNNABLE:
        out[count].state = PROC_INFO_RUNNABLE;
        break;
      case RUNNING:
        out[count].state = PROC_INFO_RUNNING;
        break;
      case BLOCKED:
        out[count].state = PROC_INFO_BLOCKED;
        break;
      default:
        out[count].state = PROC_INFO_UNKNOWN;
        break;
    }

    int j = 0;

    while (j < PROC_INFO_NAME_LEN - 1 && j < PROCNAME_MAXLEN &&
           p->name[j] != '\0') {
      out[count].name[j] = p->name[j];
      j++;
    }

    // Terminate the name and clear unused bytes.
    while (j < PROC_INFO_NAME_LEN) {
      out[count].name[j++] = '\0';
    }

    count++;
  }

  restore_interrupts(flags);
  return count;
}

struct canvas* get_canvas(void) {
  return current_process ? current_process->canvas : 0;
}

void proc_close_file(struct proc* p) {
  for (int i = 0; i < MAX_NUM_FDS; i++) {
    if (p->files[i] != 0) {
      put_file(p->files[i]);
      p->files[i] = 0;
    }
  }
}

struct file* file_lookup(int fd) {
  if (fd < 0 || fd >= MAX_NUM_FDS) {
    return 0;
  }

  return current_process->files[fd];
}

[[noreturn]] void proc_exit(int status) {
  struct proc* p = current_process;
  pagetable_t old = p->pagetable;
  mmu_switch_pagetable(mmu_ptr_to_pa(kernel_pagetable));
  p->pagetable = nullptr;
  pagetable_destroy(old);
  proc_close_file(p);
  if (p->working_dir != nullptr) {
    vfs_put(p->working_dir);
    p->working_dir = nullptr;
  }
  p->canvas = 0;
  p->canvas_pixels = 0;
  p->using_vsync = false;
  p->window = (struct window){0};

  p->exit_status = status;
  p->blocked_on = 0;
  p->state = ZOMBIE;

  console_release_focus(p->pid);
  p->focused_proc = false;

  for (int i = 0; i < NPROC; i++) {
    struct proc* child = &processes[i];

    if (child->state != UNUSED && child->parent_pid == p->pid) {
      child->parent_pid = -1;

      if (child->state == ZOMBIE) {
        child->state = UNUSED;
      }
    }
  }

  struct proc* parent = 0;
  if (p->parent_pid >= 0 && p->parent_pid < NPROC) {
    struct proc* candidate = &processes[p->parent_pid];

    if (candidate->state != UNUSED && candidate->state != ZOMBIE) {
      parent = candidate;
    }
  }

  if (parent != 0) {
    wakeup(parent);
  } else {
    p->parent_pid = -1;
    p->state = UNUSED;
  }

  scheduler();
}