#ifndef _PROC_H
#define _PROC_H

#include "constant.h"
#include "context.h"
#include "drivers/fb.h"
#include "file.h"
#include "fs/vfs.h"
#include "limits.h"
#include "ringbuf.h"
#include "types.h"
#include "vm/mmu_map.h"

#define PROC_INFO_MAX 16
#define PROC_INFO_NAME_LEN 16

enum proc_info_state {
  PROC_INFO_UNKNOWN = 0,
  PROC_INFO_USED,
  PROC_INFO_RUNNABLE,
  PROC_INFO_RUNNING,
  PROC_INFO_BLOCKED
};

typedef struct {
  int pid;
  unsigned int state;
  char name[PROC_INFO_NAME_LEN];
} proc_info_t;

enum procstate { UNUSED, USED, RUNNABLE, RUNNING, BLOCKED, ZOMBIE };

struct window {
  uint32 x;
  uint32 y;
  uint32 width;
  uint32 height;
} __attribute__((aligned(8)));

struct proc {
  enum procstate state;
  int pid;
  char name[PROCNAME_MAXLEN];
  void* stack;
  context_t* context;
  void* entry;
  void* load;
  void* blocked_on;
  ringbuf_t input_buf;
  bool focused_proc;
  struct window window;
  struct canvas* canvas;
  uint32* canvas_pixels;
  bool using_vsync;
  void* kernel_stack;
  struct file* files[MAX_NUM_FDS];
  int parent_pid;
  int exit_status;
  pagetable_t pagetable;  // top lvel page table for this process
  struct vnode* working_dir;
};

struct pinfo {
  uint32 pid;
  uint32 ppid;   // parent's PID, or (uint32)-1 if none
  uint32 state;  // your enum procstate, including ZOMBIE
  char name[20];
};

extern struct proc processes[NPROC];
extern struct proc* current_process;

struct proc* allocproc(const char* name);
void print_process_table();

int proc_get_info(proc_info_t* out, int capacity);
struct canvas* get_canvas(void);

void proc_close_file(struct proc* p);
struct file* file_lookup(int fd);
[[noreturn]] void proc_exit(int status);
#endif