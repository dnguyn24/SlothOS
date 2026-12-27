// pong.c - A box that bounces around the screen, like an old DVD screensaver.
//
// A large, fast-moving box makes screen tearing easy to spot.

#include "u_common.h"
#include "u_fb.h"

// ---------------------------------------------------------------------------
// Appearance and behaviour
// ---------------------------------------------------------------------------

#define BG_COLOR 0xFF000000u   // black
#define BOX_COLOR 0xFFFFFFFFu  // white (0xAABBGGRR)

// Box dimensions in pixels.
#define BOX_W 120
#define BOX_H 90

// Pixels moved per frame.
#define STEP_X 12
#define STEP_Y 8

// Target frame interval, in milliseconds (16 ms is about 60 frames/second).
#define FRAME_MS 16

// Where we draw: a block of pixels, how big it is, and how far apart its rows
// are. (Our own little struct, so that it cannot collide with whatever your
// drawing library calls its equivalent.)
struct pong_canvas {
  uint32* pixels;
  int pitch_w;  // distance from one row to the next, in pixels
  int w, h;     // how much of it is ours
};

// Read the ARM generic timer directly for optional timing measurements.
[[maybe_unused]] static uint64 sys_time_ms(void) {
  uint64 count, freq;
  __asm__ volatile("mrs %0, CNTPCT_EL0" : "=r"(count));
  __asm__ volatile("mrs %0, CNTFRQ_EL0" : "=r"(freq));
  freq &= 0xFFFFFFFFu;
  uint64 per_ms = freq / 1000u;
  return (per_ms == 0) ? 0 : count / per_ms;
}

// Get the process canvas and its row stride in pixels.
static int pong_get_canvas(struct pong_canvas* c) {
  struct canvas* canvas = init_canvas();

  if (!canvas || !canvas->pixels) {
    return 0;
  }

  c->pixels = canvas->pixels;
  c->pitch_w = (int)canvas->stride;
  c->w = (int)canvas->width;
  c->h = (int)canvas->height;

  return 1;
}

static void pong_frame_done(void) {}

// Wait for the compositor before drawing another frame.
static void pong_frame_wait(void) {
  wait_for_vsync();
}

// ---------------------------------------------------------------------------
// Drawing
// ---------------------------------------------------------------------------

// Fill a rectangle, clipped to the canvas. The clipping is what stops a bug
// in the bouncing arithmetic from scribbling over somebody else's pixels.
static void pong_fill(struct pong_canvas* c, int x, int y, int w, int h,
                      uint32 color) {
  int x0 = x < 0 ? 0 : x;
  int y0 = y < 0 ? 0 : y;
  int x1 = x + w > c->w ? c->w : x + w;
  int y1 = y + h > c->h ? c->h : y + h;

  for (int row = y0; row < y1; row++) {
    uint32* line = &c->pixels[row * c->pitch_w];
    for (int col = x0; col < x1; col++) {
      line[col] = color;
    }
  }
}

// ---------------------------------------------------------------------------

int main(void) {
  struct pong_canvas canvas;
  if (!pong_get_canvas(&canvas)) {
    printf("pong: nowhere to draw (try 'make qemu-fb')\r\n");
    for (;;) {
      yield();
    }
  }

  // Start in the top-left corner, moving down and to the right.
  int x = 0, y = 0;
  int vx = STEP_X, vy = STEP_Y;

  pong_fill(&canvas, 0, 0, canvas.w, canvas.h, BG_COLOR);

  for (;;) {
    pong_frame_wait();

    // Erase the box where it was...
    pong_fill(&canvas, x, y, BOX_W, BOX_H, BG_COLOR);

    // ...move it, bouncing off each edge...
    x += vx;
    y += vy;
    if (x < 0) {
      x = 0;
      vx = -vx;
    }
    if (y < 0) {
      y = 0;
      vy = -vy;
    }
    if (x + BOX_W > canvas.w) {
      x = canvas.w - BOX_W;
      vx = -vx;
    }
    if (y + BOX_H > canvas.h) {
      y = canvas.h - BOX_H;
      vy = -vy;
    }

    // ...and draw it where it is now.
    //
    // The display hardware does not know or care that we are in the middle
    // of this. It reads the screen top to bottom, continuously, so a frame
    // it shows can easily contain the top of the box from one of our frames
    // and the bottom from the next. That is tearing.
    pong_fill(&canvas, x, y, BOX_W, BOX_H, BOX_COLOR);

    pong_frame_done();
  }
}