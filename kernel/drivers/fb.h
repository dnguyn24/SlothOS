#ifndef _FB_H
#define _FB_H
#include "types.h"

#define FB_WIDTH 1280
#define FB_HEIGHT 720
#define FB_DEPTH 32

struct fb_info {
  uint32 width;    // visible width in pixels
  uint32 height;   // visible height in pixels
  uint32 pitch;    // bytes from the start of one row to the start of the next
  uint32 pitch_w;  // the same thing in units of uint32 (pitch / 4), for
                   // convenience
  uint32 depth;    // bits per pixel
  uint32* pixels;  // where to draw. NULL means "no framebuffer"
};

struct canvas {
  uint32* pixels;
  uint32 width;
  uint32 height;
  uint32 stride;  // Distance between row starts, in pixels.
};

int fb_init(void);

const struct fb_info* fb_get_info(void);

int fb_flip(unsigned int half);
#endif