#ifndef MYFS_H
#define MYFS_H

#include "blk.h"
#include "types.h"
#include "vfs.h"

#define BLOCK_SIZE 4096
#define NUM_DIRECT 12
#define NUM_INDIRECT (BLOCK_SIZE / sizeof(uint32))
#define MAX_NAME_LEN 125
#define MAGIC_NUMBER 0xDEADBEEF

#define INODES_PER_BLOCK (BLOCK_SIZE / sizeof(struct inode))
#define DIRENTS_PER_BLOCK (BLOCK_SIZE / sizeof(struct dir_entry))

struct superblock {
  uint32 magic_num;
  uint32 inode_count;
  uint32 block_count;
  uint32 block_size;
  uint32 inode_start;
  uint32 block_bitmap_start;
  uint32 data_start;
  uint32 free_blocks;
  uint32 free_inodes;
};

struct inode {
  uint32 type;
  uint32 link_num;
  uint32 size;
  uint32 blocks[12];  // Direct blocks
  uint32 indirect;    // Single indirect block
};

struct dir_entry {
  uint16 inode;
  char name[125];
};

_Static_assert(sizeof(struct superblock) == 36, "Invalid superblock size");
_Static_assert(sizeof(struct inode) == 64, "Invalid inode size");
_Static_assert(sizeof(struct dir_entry) == 128, "Invalid directory entry size");

struct fs_mount {
  struct superblock* sb;
  struct blkdev* dev;
  struct sleeplock lock;
};

struct fs_vnode {
  struct inode inode;
};

// myfs_inode.c
int myfs_read_vnode(struct vnode* v);
int myfs_write_vnode(struct vnode* v);
int64 myfs_read(struct vnode* v, uint64 off, void* buf, uint64 n);
int64 myfs_write(struct vnode* v, uint64 off, const void* buf, uint64 n);
int myfs_truncate(struct vnode* v);

// myfs_dir.c
int myfs_lookup(struct vnode* dir, const char* name, uint64* ino);
int myfs_readdir(struct vnode* dir, uint64* cookie, struct vfs_dirent* d);

// myfs_alloc.c
int myfs_alloc_block(struct fs_mount* fs, uint32* block);
int myfs_free_block(struct fs_mount* fs, uint32 block);
int myfs_alloc_inode(struct fs_mount* fs, uint32* ino);
int myfs_free_inode(struct fs_mount* fs, uint32 ino);

// myfs_inode.c
int myfs_release_tail(struct fs_mount* fs, struct inode* ip, uint64 size);

// myfs_dir.c
int myfs_create(struct vnode* dir, const char* name, enum vtype type,
                uint64* ino);

int myfs_unlink(struct vnode* dir, const char* name, struct vnode* v);

#endif