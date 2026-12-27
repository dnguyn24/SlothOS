// Run fs_trace() in kernel/fs/fs_selftest.c to follow a FAT read in GDB.

#include "u_common.h"
#include "u_fs.h"
#include "u_syscalls.h"

int main(void) {
  int err = fs_trace();
  if (err < 0) {
    printf("fstrace: %s\r\n", strerror(err));
    return 1;
  }
  return 0;
}
