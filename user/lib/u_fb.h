#ifndef U_FB_H
#define U_FB_H

#include "u_types.h"

// #define FB_INFO_BASE 0x1400000

#define FB_BLACK 0xFF000000u
#define FB_WHITE 0xFFFFFFFFu
#define FB_GREEN 0xFF00FF00u
#define FB_BACKGROUND 0xFF406F2Eu

// Must match the kernel's framebuffer metadata layout.
// struct fb_info {
//     uint32 width;
//     uint32 height;
//     uint32 pitch;      // Bytes between rows.
//     uint32 pitch_w;    // Pixels between rows.
//     uint32 depth;
//     uint32* pixels;
// };

struct canvas {
  uint32* pixels;
  uint32 width;
  uint32 height;
  uint32 stride;  // Distance between row starts, in pixels.
};

// Coordinates are relative to the canvas's top-left corner.
void fb_set_pixel(struct canvas* canvas, uint32 x, uint32 y, uint32 color);

void fb_fill_rect(struct canvas* canvas, uint32 x, uint32 y, uint32 width,
                  uint32 height, uint32 color);

void draw_char(struct canvas* canvas, uint32 x, uint32 y, uint32 color,
               char character, uint32 scale);

void draw_string(struct canvas* canvas, uint32 x, uint32 y, uint32 color,
                 const char* string, uint32 scale);

#endif