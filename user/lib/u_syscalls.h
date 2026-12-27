#ifndef U_SYSCALLS_H
#define U_SYSCALLS_H

#include "u_types.h"

struct pinfo {
  uint32 pid;
  uint32 ppid;
  uint32 state;
  char name[20];
};

struct canvas;

int yield(void);
uint64 ticks(void);
int getpid(void);

int64 write(int fd, const void* buf, uint64 n);
int64 read(int fd, void* buf, uint64 n);
int64 peek(int fd);

int process_info(struct pinfo* buf, int max);
struct canvas* init_canvas(void);
int wait_for_vsync(void);

[[noreturn]] void exit(int status);
int spawn(const char* name, int stdin_fd, int stdout_fd);
int wait(int pid);

#endif