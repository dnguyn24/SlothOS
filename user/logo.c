#include "lib/u_common.h"
#include "lib/u_fb.h"
#include "sloth_data.h"

int main(void) {
  struct canvas* canvas = init_canvas();

  if (!canvas || !canvas->pixels) {
    printf("logo: nowhere to draw\r\n");
    for (;;) {
      yield();
    }
  }

  struct canvas screen = *canvas;

  // Enlarge each image pixel into a square, up to 6 x 6 screen pixels.
  uint32 scale = 6;
  if (screen.width / sloth.width < scale) {
    scale = screen.width / sloth.width;
  }
  if (screen.height / sloth.height < scale) {
    scale = screen.height / sloth.height;
  }

  if (scale == 0) {
    printf("logo: the display is too small for the sloth\r\n");
    for (;;) {
      yield();
    }
  }

  uint32 left = (screen.width - sloth.width * scale) / 2;
  uint32 top = (screen.height - sloth.height * scale) / 2;

  // Pixel channels below are blended over this black canvas background.
  fb_fill_rect(&screen, 0, 0, screen.width, screen.height, FB_BACKGROUND);

  for (uint32 y = 0; y < sloth.height; y++) {
    for (uint32 x = 0; x < sloth.width; x++) {
      size_t index = ((size_t)y * sloth.width + x) * sloth.bytes_per_pixel;
      uint32 alpha = sloth.pixel_data[index + 3];

      // Transparent pixels leave the canvas unchanged.
      if (alpha == 0) {
        continue;
      }

      // Blend partially transparent edges into the black background.
      uint32 inverse_alpha = 255 - alpha;

      uint32 red =
          (sloth.pixel_data[index] * alpha + 0x2E * inverse_alpha + 127) / 255;

      uint32 green =
          (sloth.pixel_data[index + 1] * alpha + 0x6F * inverse_alpha + 127) /
          255;

      uint32 blue =
          (sloth.pixel_data[index + 2] * alpha + 0x40 * inverse_alpha + 127) /
          255;
      // The kernel requests RGB byte order on little-endian AArch64.
      uint32 color = 0xFF000000u | red | (green << 8) | (blue << 16);
      fb_fill_rect(&screen, left + x * scale, top + y * scale, scale, scale,
                   color);
    }
  }

  const char* text = "SlothOS \x01";
  uint32 length = 0;

  while (text[length] != '\0') {
    length++;
  }

  uint32 text_width = length * 8 * scale;
  uint32 x = (screen.width - text_width) / 2;
  uint32 y = top + sloth.height * scale + 20;
  draw_string(&screen, x, y, 0xFFFFFFFF, text, scale);

  for (;;) {
    yield();
  }
}
