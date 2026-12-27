#include "console.h"
#include "debug.h"
#include "drivers/fb.h"
#include "drivers/timer.h"
#include "drivers/uart.h"
#include "exceptions.h"
#include "fs/fs_init.h"
#include "fs/fs_selftest.h"
#include "init.h"
#include "interrupts.h"
#include "memlayout.h"
#include "printf.h"
#include "proc.h"
#include "scheduling.h"
#include "uaccess.h"
#include "utils.h"
#include "vm/mmu_init.h"
#include "vm/mmu_test.h"

extern int pi_main(void);

int kernel_main(void) {
  console_init();
  uart_init();
  printf("Hello world from SlothOS!\r\n");

  exception_init(exception_vector_table);
  mmu_run_tests();
  int fb = fb_init();
  mmu_init();

  if (fb) {
    const struct fb_info* info = fb_get_info();

    printf("Framebuffer: %u x %u, %u bits per pixel\r\n", info->width,
           info->height, info->depth);

    printf("Pitch: %u bytes per row\r\n", info->pitch);

    printf("Pixel memory: 0x%p\r\n", (uintptr_t)info->pixels);

    memset(info->pixels, 0, (uint64)info->pitch * info->height * 2);
  } else {
    printf("No framebuffer; continuing on serial console.\r\n");
  }

  fs_init();

#if FS_SELFTEST
  fs_selftest();
#endif

  init();
  print_process_table();

  timer_init(timer_callback);
  enable_interrupt_controller();

  resume(&processes[0]);
}