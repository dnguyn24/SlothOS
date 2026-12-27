#include "compositor.h"

#include "console.h"
#include "debug.h"
#include "drivers/fb.h"
#include "drivers/timer.h"
#include "proc.h"
#include "scheduling.h"
#include "utils.h"

#define BORDER 2U

#define BORDER_COLOR 0xFF606060U
#define FOCUS_COLOR 0xFF00FF00U

static uint64 next_refresh = REFRESH_TICKS;

static unsigned int half = 1;

static char vsync_channel;

static void fill_rect(uint32* target, uint32 stride, uint32 x, uint32 y,
                      uint32 width, uint32 height, uint32 color) {
  for (uint32 row = 0; row < height; row++) {
    uint32* line = target + (uint64)(y + row) * stride + x;

    for (uint32 col = 0; col < width; col++) {
      line[col] = color;
    }
  }
}

static void draw_border(uint32* target, const struct fb_info* fb,
                        const struct proc* p, uint32 color) {
  const struct window* w = &p->window;

  fill_rect(target, fb->pitch_w, w->x - BORDER, w->y - BORDER,
            w->width + 2 * BORDER, BORDER, color);

  fill_rect(target, fb->pitch_w, w->x - BORDER, w->y + w->height,
            w->width + 2 * BORDER, BORDER, color);

  fill_rect(target, fb->pitch_w, w->x - BORDER, w->y, BORDER, w->height, color);

  fill_rect(target, fb->pitch_w, w->x + w->width, w->y, BORDER, w->height,
            color);
}

void compositor_tick(void) {
  uint64 ticks = timer_get_ticks();
  if (ticks < next_refresh) {
    return;
  }
  next_refresh = ticks - ticks % REFRESH_TICKS + REFRESH_TICKS;

  const struct fb_info* fb = fb_get_info();
  if (!fb->pixels) {
    return;
  }

  uint64 frame_bytes = (uint64)fb->height * fb->pitch;
  uint8* back = (uint8*)fb->pixels + half * frame_bytes;
  const uint8* front = (const uint8*)fb->pixels + (half ^ 1U) * frame_bytes;
  int focus = console_get_foreground_pid();

  for (int i = 0; i < NPROC; i++) {
    const struct proc* p = &processes[i];
    if (p->state == UNUSED || !p->canvas || !p->canvas_pixels) {
      continue;
    }

    const struct window* w = &p->window;
    CHECK(w->x >= BORDER && w->y >= BORDER &&
          (uint64)w->x + w->width + BORDER <= fb->width &&
          (uint64)w->y + w->height + BORDER <= fb->height);

    uint64 offset = (uint64)w->y * fb->pitch + (uint64)w->x * sizeof(uint32);
    uint64 row_bytes = (uint64)w->width * sizeof(uint32);
    const uint8* src = (const uint8*)p->canvas_pixels;
    uint64 src_pitch = row_bytes;

    if (p->using_vsync &&
        !(p->state == BLOCKED && p->blocked_on == &vsync_channel)) {
      src = front + offset;
      src_pitch = fb->pitch;
    }

    for (uint32 row = 0; row < w->height; row++) {
      memcpy(back + offset + (uint64)row * fb->pitch,
             src + (uint64)row * src_pitch, row_bytes);
    }

    draw_border((uint32*)back, fb, p,
                p->pid == focus ? FOCUS_COLOR : BORDER_COLOR);
  }

  if (fb_flip(half)) {
    half ^= 1U;
  }
  wakeup(&vsync_channel);
}

void wait_for_vsync(void) {
  if (!fb_get_info()->pixels || !current_process->canvas) {
    return;
  }

  current_process->using_vsync = true;
  block(&vsync_channel);
}