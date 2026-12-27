#ifndef __LIB_U_COMMON_H
#define __LIB_U_COMMON_H

#include "u_syscalls.h"
#include "u_types.h"
#define PROC_INFO_MAX 16
#define PROC_INFO_NAME_LEN 16

enum proc_info_state {
  PROC_INFO_UNKNOWN = 0,
  PROC_INFO_USED,
  PROC_INFO_RUNNABLE,
  PROC_INFO_RUNNING,
  PROC_INFO_BLOCKED,
  PROC_INFO_ZOMBIE
};

void printf(const char* fmt, ...);

int getc(void);
int hasc(void);

#endif  // __LIB_U_COMMON_H
