#include "u_fb.h"

#include "font8x8.h"

void fb_set_pixel(struct canvas* canvas, uint32 x, uint32 y, uint32 color) {
  if (!canvas || !canvas->pixels) {
    return;
  }

  if (x >= canvas->width || y >= canvas->height) {
    return;
  }

  canvas->pixels[(size_t)y * canvas->stride + x] = color;
}

void fb_fill_rect(struct canvas* canvas, uint32 x, uint32 y, uint32 width,
                  uint32 height, uint32 color) {
  if (!canvas || !canvas->pixels) {
    return;
  }

  if (x >= canvas->width || y >= canvas->height) {
    return;
  }

  // Clip the rectangle to the canvas's right and bottom edges.
  // Subtraction avoids overflowing when calculating x + width.
  if (width > canvas->width - x) {
    width = canvas->width - x;
  }

  if (height > canvas->height - y) {
    height = canvas->height - y;
  }

  for (uint32 row = 0; row < height; row++) {
    uint32* dest = canvas->pixels + (size_t)(y + row) * canvas->stride + x;

    for (uint32 col = 0; col < width; col++) {
      dest[col] = color;
    }
  }
}

void draw_char(struct canvas* canvas, uint32 x, uint32 y, uint32 color,
               char character, uint32 scale) {
  unsigned char index = (unsigned char)character;

  if (index > 127) {
    return;
  }
  const char* glyph = font8x8_basic[index];

  for (int row = 0; row < 8; row++) {
    uint8 row_bits = (uint8)glyph[row];

    for (int bit_pos = 0; bit_pos < 8; bit_pos++) {
      if (row_bits & (1u << bit_pos)) {
        uint32 block_x = x + bit_pos * scale;
        uint32 block_y = y + row * scale;
        fb_fill_rect(canvas, block_x, block_y, scale, scale, color);
      }
    }
  }
}

void draw_string(struct canvas* canvas, uint32 x, uint32 y, uint32 color,
                 const char* string, uint32 scale) {
  for (int i = 0; string[i] != '\0'; i++) {
    draw_char(canvas, x, y, color, string[i], scale);
    x += 8 * scale;
  }
}