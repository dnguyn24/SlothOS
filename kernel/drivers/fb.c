#include "fb.h"

#include "mbox.h"

static struct fb_info framebuffer;

const struct fb_info* fb_get_info(void) {
  return &framebuffer;
}

// Must be 16-byte aligned: the low 4 bits of its address encode the channel.
static volatile uint32 __attribute__((aligned(16))) mbox_buf[36];  // 35 used

int fb_init(void) {
  mbox_buf[0] = 35 * 4;        // total size of this buffer, in bytes
  mbox_buf[1] = MBOX_REQUEST;  // 0 == "this is a request"

  mbox_buf[2] = MBOX_TAG_SET_PHYS_WH;  // set the display resolution
  mbox_buf[3] = 8;                     // value buffer is 2 x uint32
  mbox_buf[4] = 0;
  mbox_buf[5] = FB_WIDTH;
  mbox_buf[6] = FB_HEIGHT;

  mbox_buf[7] = MBOX_TAG_SET_VIRT_WH;  // set the in-memory buffer size
  mbox_buf[8] = 8;  // Two uint32 values for virtual width and height.
  mbox_buf[9] = 0;
  mbox_buf[10] = FB_WIDTH;
  mbox_buf[11] = FB_HEIGHT * 2;

  mbox_buf[12] = MBOX_TAG_SET_VIRT_OFFS;  // no panning
  mbox_buf[13] = 8;
  mbox_buf[14] = 0;
  mbox_buf[15] = 0;  // x offset
  mbox_buf[16] = 0;  // y offset

  mbox_buf[17] = MBOX_TAG_SET_DEPTH;
  mbox_buf[18] = 4;
  mbox_buf[19] = 0;
  mbox_buf[20] = FB_DEPTH;  // 32 bits per pixel

  mbox_buf[21] = MBOX_TAG_SET_PIX_ORDER;
  mbox_buf[22] = 4;
  mbox_buf[23] = 0;
  mbox_buf[24] = 1;  // 1 == RGB

  mbox_buf[25] = MBOX_TAG_GET_FB;  // allocate the framebuffer
  mbox_buf[26] = 8;
  mbox_buf[27] = 0;
  mbox_buf[28] = 4096;  // request 4 KiB alignment;
  mbox_buf[29] = 0;     // ...the GPU replaces [28] with the bus address
                        //    and [29] with the size in bytes

  mbox_buf[30] = MBOX_TAG_GET_PITCH;  // ask how many bytes a row takes
  mbox_buf[31] = 4;
  mbox_buf[32] = 0;
  mbox_buf[33] = 0;  // ...the GPU replaces [33] with the pitch

  mbox_buf[34] = MBOX_TAG_LAST;  // end of tag list

  struct fb_info* info = &framebuffer;
  *info = (struct fb_info){0};

  if (!mbox_call(mbox_buf)) {
    return 0;  // the GPU said no
  }

  uintptr_t pixel_address = MBOX_BUS_TO_PHYS(mbox_buf[28]);

  if (pixel_address == 0 || mbox_buf[29] == 0 || mbox_buf[20] != FB_DEPTH ||
      mbox_buf[33] == 0) {
    return 0;
  }

  uint32 width = mbox_buf[5];
  uint32 height = mbox_buf[6];
  uint32 pitch = mbox_buf[33];

  uint64 double_check = (uint64)pitch * height * 2;

  if (!width || !height || (uint64)mbox_buf[10] < width ||
      (uint64)mbox_buf[11] < (uint64)height * 2 ||
      (uint64)pitch < (uint64)width * sizeof(uint32) ||
      pitch % sizeof(uint32) != 0 || double_check > mbox_buf[29]) {
    return 0;
  }

  info->width = width;
  info->height = height;
  info->pitch = pitch;
  info->pitch_w = info->pitch / sizeof(uint32);
  info->depth = mbox_buf[20];
  info->pixels = (uint32*)KERNEL_PHYS_TO_VIRT(pixel_address);
  return 1;
}

static volatile uint32 __attribute__((aligned(16))) flip_buf[8];

int fb_flip(unsigned int half) {
  if (!framebuffer.pixels || half > 1) {
    return 0;
  }

  uint32 y = half * framebuffer.height;

  flip_buf[0] = sizeof(flip_buf);
  flip_buf[1] = MBOX_REQUEST;
  flip_buf[2] = MBOX_TAG_SET_VIRT_OFFS;
  flip_buf[3] = 8;
  flip_buf[4] = 8;
  flip_buf[5] = 0;
  flip_buf[6] = y;
  flip_buf[7] = MBOX_TAG_LAST;

  __asm__ volatile("dsb sy" ::: "memory");

  int ok = mbox_call(flip_buf);

  __asm__ volatile("dsb sy" ::: "memory");

  return ok && (flip_buf[4] & MBOX_SUCCESS) && flip_buf[5] == 0 &&
         flip_buf[6] == y;
}