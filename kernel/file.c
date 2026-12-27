#include "file.h"

#include "fs/vfs.h"
#include "limits.h"

struct file console_file = {
    .type = FILE_CONSOLE,
    .ref_count = 1,
};

static struct file open[NPROC * MAX_NUM_FDS];

struct file* alloc_file(int flags) {
  for (int i = 0; i < NPROC * MAX_NUM_FDS; i++) {
    if (open[i].ref_count == 0) {
      open[i] = (struct file){
          .type = FILE_VNODE,
          .ref_count = 1,
          .flags = flags,
      };
      sleeplock_init(&open[i].lock, "file");
      return &open[i];
    }
  }
  return nullptr;
}

void put_file(struct file* file) {
  file->ref_count--;

  if (file->ref_count == 0 && file->vnode != nullptr) {
    vfs_put(file->vnode);
    file->vnode = nullptr;
  }
}