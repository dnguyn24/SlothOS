#include "sleeplock.h"
#include "types.h"
enum resource_type { FILE_CONSOLE, FILE_VNODE };

#define O_RDONLY 0x000
#define O_WRONLY 0x001
#define O_RDWR 0x002
#define O_CREAT 0x040   // create the file if it does not exist
#define O_TRUNC 0x200   // make it empty
#define O_APPEND 0x400  // every write goes to the end of the file

// lseek()'s `whence`.
#define SEEK_SET 0
#define SEEK_CUR 1
#define SEEK_END 2

struct file {
  enum resource_type type;
  int ref_count;
  int flags;
  struct vnode* vnode;
  uint64 offset;
  struct sleeplock lock;
};

extern struct file console_file;

struct file* alloc_file(int flags);
void put_file(struct file* file);