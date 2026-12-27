#include "u_vterm.h"

#include "u_string.h"

int term_init(term_t* term, const struct canvas* canvas, uint32 scale,
              uint32 text_color, uint32 background_color) {
  if (!term || !canvas || !canvas->pixels || canvas->stride < canvas->width ||
      scale == 0 || scale > canvas->width / 8 || scale > canvas->height / 8) {
    return 0;
  }

  *term = (term_t){
      .canvas = *canvas,
      .scale = scale,
      .columns = canvas->width / (8 * scale),
      .rows = canvas->height / (8 * scale),
      .column = 0,
      .row = 0,
      .text_color = text_color,
      .background_color = background_color,
  };

  term_clear(term);
  return 1;
}

void term_clear(term_t* term) {
  if (!term || !term->canvas.pixels) {
    return;
  }

  fb_fill_rect(&term->canvas, 0, 0, term->canvas.width, term->canvas.height,
               term->background_color);

  term->column = 0;
  term->row = 0;
}

static void term_scroll_up(term_t* term) {
  struct canvas* canvas = &term->canvas;
  uint32 line_height = 8 * term->scale;
  uint32 text_height = term->rows * line_height;

  // Move the remaining text up by one character row.
  // Copy top to bottom because the source and destination overlap.
  for (uint32 y = 0; y < text_height - line_height; y++) {
    uint32* dest = canvas->pixels + (size_t)y * canvas->stride;

    const uint32* src =
        canvas->pixels + (size_t)(y + line_height) * canvas->stride;

    for (uint32 x = 0; x < canvas->width; x++) {
      dest[x] = src[x];
    }
  }

  uint32 last_row_y = text_height - line_height;

  // Clear the last character row and any unused pixels below it.
  fb_fill_rect(canvas, 0, last_row_y, canvas->width,
               canvas->height - last_row_y, term->background_color);

  term->row = term->rows - 1;
  term->column = 0;
}

void term_putc(term_t* term, char character) {
  if (!term || !term->canvas.pixels || term->columns == 0 || term->rows == 0) {
    return;
  }

  if (character == '\r') {
    term->column = 0;
    return;
  }

  if (character == '\n') {
    term->column = 0;
    term->row++;

    if (term->row >= term->rows) {
      term_scroll_up(term);
    }

    return;
  }

  // Wrap when the next character needs a new row.
  if (term->column >= term->columns) {
    term->column = 0;
    term->row++;
  }

  if (term->row >= term->rows) {
    term_scroll_up(term);
  }

  uint32 cell_size = 8 * term->scale;
  uint32 x = term->column * cell_size;
  uint32 y = term->row * cell_size;

  fb_fill_rect(&term->canvas, x, y, cell_size, cell_size,
               term->background_color);

  draw_char(&term->canvas, x, y, term->text_color, character, term->scale);

  term->column++;
}

void term_write(term_t* term, const char* string) {
  if (!string) {
    return;
  }

  while (*string != '\0') {
    term_putc(term, *string++);
  }
}

int term_printf(term_t* term, const char* format, ...) {
  if (!term || term->columns == 0 || term->rows == 0) {
    return -1;
  }

  char buffer[1024];
  va_list args;

  va_start(args, format);
  int length = vsnprintf(buffer, sizeof(buffer), format, args);
  va_end(args);

  if (length < 0) {
    return -1;
  }

  if ((size_t)length >= sizeof(buffer)) {
    length = (int)sizeof(buffer) - 1;
  }

  for (int i = 0; i < length; i++) {
    term_putc(term, buffer[i]);
  }

  return length;
}

int term_backspace(term_t* term) {
  if (!term || !term->canvas.pixels || term->columns == 0 || term->rows == 0 ||
      term->row >= term->rows) {
    return 0;
  }

  if (term->column > 0) {
    term->column--;
  } else if (term->row > 0) {
    term->row--;
    term->column = term->columns - 1;
  } else {
    return 0;
  }

  uint32 cell_size = 8 * term->scale;

  fb_fill_rect(&term->canvas, term->column * cell_size, term->row * cell_size,
               cell_size, cell_size, term->background_color);

  return 1;
}
