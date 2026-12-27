#include "console.h"

#include "context.h"
#include "interrupts.h"
#include "printf.h"
#include "proc.h"
#include "scheduling.h"

extern struct proc* current_process;
static int foreground_pid;

enum input_state { NORMAL, SEEN_ESC, SEEN_ESC_BRACKET };

static enum input_state key_state = NORMAL;

void console_init(void) {
  foreground_pid = -1;
}

static void deliver_byte(uint8 byte) {
  if (foreground_pid == -1) {
    return;
  }
  struct proc* p = &processes[foreground_pid];
  ringbuf_push(&p->input_buf, byte);
  wakeup(&p->input_buf);
}

void console_handle_input(uint8 c) {
  if (key_state == NORMAL) {
    if (c == 27) {
      key_state = SEEN_ESC;
      return;
    }
    deliver_byte(c);
    return;
  }

  if (key_state == SEEN_ESC) {
    if (c == '[') {
      key_state = SEEN_ESC_BRACKET;
      return;
    }
    key_state = NORMAL;
    deliver_byte(27);
    console_handle_input(c);
    return;
  }

  if (key_state == SEEN_ESC_BRACKET) {
    key_state = NORMAL;
    if (c == 'Z') {
      for (int i = 1; i <= NPROC; i++) {
        int index = (foreground_pid + i) % NPROC;
        struct proc* p = &processes[index];

        if (p->state != UNUSED && p->state != ZOMBIE && p->focused_proc) {
          foreground_pid = p->pid;
          printf("\r\nKeyboard focus: pid %d \"%s\"\r\n", p->pid, p->name);
          break;
        }
      }
      return;
    }

    deliver_byte(27);
    deliver_byte('[');
    console_handle_input(c);
    return;
  }
}

int console_getc(void) {
  for (;;) {
    unsigned long flags = disable_interrupts();
    current_process->focused_proc = true;

    if (foreground_pid == -1) {
      foreground_pid = current_process->pid;
    }

    uint8 c;
    if (ringbuf_pop(&current_process->input_buf, &c)) {
      restore_interrupts(flags);
      return c;
    }

    block(&current_process->input_buf);
  }
}

int console_hasc(void) {
  unsigned long flags = disable_interrupts();

  current_process->focused_proc = true;

  if (foreground_pid == -1) {
    foreground_pid = current_process->pid;
  }

  int count = (int)current_process->input_buf.count;
  restore_interrupts(flags);
  return count;
}

int console_get_foreground_pid(void) {
  return foreground_pid;
}

void console_release_focus(int pid) {
  if (foreground_pid != pid) {
    return;
  }

  foreground_pid = -1;

  int parent_pid = processes[pid].parent_pid;
  if (parent_pid >= 0 && parent_pid < NPROC) {
    struct proc* parent = &processes[parent_pid];

    if (parent->state != UNUSED && parent->state != ZOMBIE &&
        parent->focused_proc) {
      foreground_pid = parent_pid;
      return;
    }
  }

  for (int i = 1; i < NPROC; i++) {
    int index = (pid + i) % NPROC;
    struct proc* p = &processes[index];

    if (p->state != UNUSED && p->state != ZOMBIE && p->focused_proc) {
      foreground_pid = index;
      return;
    }
  }
}

void sys_console_focus(void) {
  struct proc* p = current_process;
  if (p->focused_proc) {
    return;
  }

  p->focused_proc = true;

  if (foreground_pid == -1 || foreground_pid == p->parent_pid) {
    foreground_pid = p->pid;
  }
}