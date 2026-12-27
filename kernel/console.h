#ifndef CONSOLE_H
#define CONSOLE_H

#include "ringbuf.h"

void console_init(void);
void console_handle_input(uint8 byte);
int console_getc(void);
int console_hasc(void);
int console_get_foreground_pid(void);
void console_release_focus(int pid);
void sys_console_focus(void);
#endif