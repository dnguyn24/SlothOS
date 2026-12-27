#include "context.h"

#define SYS_yield 0
#define SYS_ticks 1
#define SYS_write 2
#define SYS_read 3
#define SYS_peek 4
#define SYS_getpid 5
#define SYS_process_info 6
#define SYS_init_canvas 7
#define SYS_wait_for_vsync 8
#define SYS_spawn 9
#define SYS_exit 10
#define SYS_wait 11
#define SYS_close 13
#define SYS_open 14
#define SYS_lseek 15
#define SYS_stat 16
#define SYS_fstat 17
#define SYS_readdir 18
#define SYS_mkdir 19
#define SYS_unlink 20
#define SYS_chdir 21
#define SYS_getcwd 22
#define SYS_fs_trace 90
[[noreturn]] void handle_syscall(context_t* ctx, unsigned int call_num);