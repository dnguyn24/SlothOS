#ifndef _U_STERM_H
#define _U_STERM_H

#include "u_types.h"

// Serial counterpart to u_vterm. Output goes to the selected descriptor
// and uses ANSI escape sequences for screen and cursor control. The caller
// handles input and line editing.

struct sterm {
  int fd;  // where output goes: descriptor 1 (stdout) after sterm_init()
};

// Set up `t` to write to standard output (descriptor 1). Does not clear the
// screen; call sterm_clear() if you want that.
void sterm_init(struct sterm* t);

// Clear the whole screen and put the cursor at the top left.
void sterm_clear(struct sterm* t);

// Write one character. '\n' moves to the start of the next line (it is sent
// as "\r\n"); everything else, including '\r', '\b' and '\t', is sent as is
// and interpreted by your computer's terminal. To erase the character before
// the cursor, send "\b \b" (back up, overwrite with a space, back up).
void sterm_putc(struct sterm* t, char ch);

// Write a NUL-terminated string, with the same treatment of '\n'.
void sterm_puts(struct sterm* t, const char* s);

// Format like printf() and write the result. Supports %c, %s, %d, %i, %u,
// %x, %X, %p and %%, the length modifiers l and ll, a minimum field width,
// and the flags '-' (left-align) and '0' (pad with zeros). Output longer than
// STERM_PRINTF_MAX bytes is cut off.
#define STERM_PRINTF_MAX 256
void sterm_printf(struct sterm* t, const char* fmt, ...)
    __attribute__((format(printf, 2, 3)));

#endif  // _U_STERM_H
