#include "fs/myfs.h"

#include "fs/fs_init.h"
#include "utils.h"

// Keep the mounted filesystem and its superblock in memory.
static struct fs_mount volume;
static struct superblock super;

// Ceiling division for calculating bitmap and inode table sizes.
static uint64 ceil_div(uint64 n, uint64 d) {
  return (n + d - 1) / d;
}

static int myfs_mount(struct mount* m) {
  // Only mount one MyFS volume at a time.
  if (volume.dev != nullptr) {
    return -EBUSY;
  }

  // Read the superblock from block 0.
  struct buf* b = bread(m->dev, 0);

  if (b == nullptr) {
    return -EIO;
  }

  // Copy the superblock before releasing the buffer.
  struct superblock sb;
  memcpy(&sb, b->data, sizeof(sb));
  brelse(b);

  // Check the magic number and block size.
  if (sb.magic_num != MAGIC_NUMBER || sb.block_size != BLOCK_SIZE) {
    return -EINVAL;
  }

  // Calculate the expected number of blocks.
  uint64 blocks = m->dev->nsectors / (BLOCK_SIZE / BLK_SECTOR_SIZE);

  // Check block and inode counts.
  if (sb.block_count != blocks || sb.inode_count != blocks / 4 ||
      sb.inode_count < 2) {
    return -EINVAL;
  }

  // Inode numbers must fit in a directory entry.
  uint16 last_ino = sb.inode_count - 1;

  if (last_ino != sb.inode_count - 1) {
    return -EINVAL;
  }

  // Calculate the expected disk layout from the design document.
  uint64 bits_per_block = BLOCK_SIZE * 8;

  uint64 inode_bitmap_start = 1 + ceil_div(blocks, bits_per_block);

  uint64 inode_start =
      inode_bitmap_start + ceil_div(sb.inode_count, bits_per_block);

  uint64 data_start = inode_start + ceil_div(sb.inode_count, INODES_PER_BLOCK);

  // Check that the superblock contains the correct layout.
  if (sb.block_bitmap_start != 1 || sb.inode_start != inode_start ||
      sb.data_start != data_start || data_start >= blocks) {
    return -EINVAL;
  }

  // Inode 0 is reserved and inode 1 belongs to root.
  // Root also needs at least one data block for . and ..
  if (sb.free_inodes > sb.inode_count - 2 ||
      sb.free_blocks >= blocks - data_start) {
    return -EINVAL;
  }

  // Set the filesystem's block size.
  if (blk_set_block_size(m->dev, BLOCK_SIZE) != 0) {
    return -EINVAL;
  }

  // Save the superblock and device in the filesystem state.
  super = sb;

  sleeplock_init(&volume.lock, "myfs");
  volume.sb = &super;
  volume.dev = m->dev;

  // Initialize the VFS mount.
  m->fs = &volume;
  m->root_ino = 1;

  return 0;
}

static int locked_read_vnode(struct vnode* v) {
  struct fs_mount* fs = v->mnt->fs;

  sleeplock_acquire(&fs->lock);
  int result = myfs_read_vnode(v);
  sleeplock_release(&fs->lock);

  return result;
}

static int64 locked_read(struct vnode* v, uint64 off, void* buf, uint64 n) {
  struct fs_mount* fs = v->mnt->fs;

  sleeplock_acquire(&fs->lock);
  int64 result = myfs_read(v, off, buf, n);
  sleeplock_release(&fs->lock);

  return result;
}

static int64 locked_write(struct vnode* v, uint64 off, const void* buf,
                          uint64 n) {
  struct fs_mount* fs = v->mnt->fs;

  sleeplock_acquire(&fs->lock);
  int64 result = myfs_write(v, off, buf, n);
  sleeplock_release(&fs->lock);

  return result;
}

static int locked_truncate(struct vnode* v) {
  struct fs_mount* fs = v->mnt->fs;

  sleeplock_acquire(&fs->lock);
  int result = myfs_truncate(v);
  sleeplock_release(&fs->lock);

  return result;
}

static int locked_lookup(struct vnode* dir, const char* name, uint64* ino) {
  struct fs_mount* fs = dir->mnt->fs;

  sleeplock_acquire(&fs->lock);
  int result = myfs_lookup(dir, name, ino);
  sleeplock_release(&fs->lock);

  return result;
}

static int locked_readdir(struct vnode* dir, uint64* cookie,
                          struct vfs_dirent* d) {
  struct fs_mount* fs = dir->mnt->fs;

  sleeplock_acquire(&fs->lock);
  int result = myfs_readdir(dir, cookie, d);
  sleeplock_release(&fs->lock);

  return result;
}

static int locked_create(struct vnode* dir, const char* name, enum vtype type,
                         uint64* ino) {
  struct fs_mount* fs = dir->mnt->fs;

  sleeplock_acquire(&fs->lock);
  int result = myfs_create(dir, name, type, ino);
  sleeplock_release(&fs->lock);

  return result;
}

static int locked_unlink(struct vnode* dir, const char* name, struct vnode* v) {
  struct fs_mount* fs = dir->mnt->fs;

  sleeplock_acquire(&fs->lock);
  int result = myfs_unlink(dir, name, v);
  sleeplock_release(&fs->lock);

  return result;
}

// Register filesystem operations with the VFS.
const struct fs_ops myfs_ops = {
    .name = "myfs",
    .mount = myfs_mount,
    .read_vnode = locked_read_vnode,
    .read = locked_read,
    .write = locked_write,
    .truncate = locked_truncate,
    .lookup = locked_lookup,
    .readdir = locked_readdir,
    .create = locked_create,
    .unlink = locked_unlink,
};