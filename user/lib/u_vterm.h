#ifndef U_VTERM_H
#define U_VTERM_H

#include "u_fb.h"

#define TERM_NAVY 0xFF3A1F0Bu
#define TERM_LIGHT_BG FB_WHITE

typedef struct {
  struct canvas canvas;

  uint32 scale;

  uint32 columns;
  uint32 rows;

  uint32 column;
  uint32 row;

  uint32 text_color;
  uint32 background_color;
} term_t;

int term_init(term_t* term, const struct canvas* canvas, uint32 scale,
              uint32 text_color, uint32 background_color);

void term_clear(term_t* term);
void term_putc(term_t* term, char character);
void term_write(term_t* term, const char* string);

int term_printf(term_t* term, const char* format, ...);

int term_backspace(term_t* term);
#endif