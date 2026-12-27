#include "fs/myfs.h"
#include "utils.h"

// Update a bitmap bit and its corresponding superblock counter.
static int update_bit(struct fs_mount* fs, struct buf* map, uint32 bit,
                      uint32* free_count, bool alloc) {
  struct buf* super = bread(fs->dev, 0);

  if (super == nullptr) {
    return -EIO;
  }

  uint8* byte = &map->data[bit / 8];
  uint8 mask = 1u << (bit % 8);

  uint8 old_byte = *byte;
  uint32 old_count = *free_count;

  // Set the bit for allocation or clear it for freeing.
  if (alloc) {
    *byte |= mask;
  } else {
    *byte &= ~mask;
  }

  // Write the updated bitmap to disk.
  if (bwrite(map) != 0) {
    *byte = old_byte;
    brelse(super);
    return -EIO;
  }

  // Update the free count in the superblock.
  *free_count = alloc ? old_count - 1 : old_count + 1;

  memcpy(super->data, fs->sb, sizeof(*fs->sb));

  // Write the updated superblock to disk.
  if (bwrite(super) != 0) {
    // Restore the previous count and attempt to undo the bitmap change.
    *free_count = old_count;
    memcpy(super->data, fs->sb, sizeof(*fs->sb));

    *byte = old_byte;
    (void)bwrite(map);

    brelse(super);
    return -EIO;
  }

  brelse(super);

  return 0;
}

// Allocate or free a block or inode using its bitmap.
static int change_bitmap(struct fs_mount* fs, bool inode, bool alloc,
                         uint32* number) {
  struct superblock* sb = fs->sb;

  uint32 bits = BLOCK_SIZE * 8;
  uint32 start = sb->block_bitmap_start;

  // Skip reserved inodes and metadata blocks.
  uint32 first = inode ? 2 : sb->data_start;
  uint32 end = inode ? sb->inode_count : sb->block_count;

  uint32* count = inode ? &sb->free_inodes : &sb->free_blocks;

  // The inode bitmap follows the block bitmap.
  if (inode) {
    start += (sb->block_count + bits - 1) / bits;
  }

  if (alloc) {
    // No free blocks or inodes remaining.
    if (*count == 0) {
      return -ENOSPC;
    }
  } else {
    // Check that the number being freed is valid.
    if (*number < first || *number >= end) {
      return -EINVAL;
    }

    // Only examine the bit being freed.
    first = *number;
    end = first + 1;
  }

  uint32 i = first;

  while (i < end) {
    uint32 base = (i / bits) * bits;

    // Read the bitmap block containing this bit.
    struct buf* map = bread(fs->dev, start + i / bits);

    if (map == nullptr) {
      return -EIO;
    }

    // Scan the bits in the current bitmap block.
    for (; i < end && i - base < bits; i++) {
      uint32 bit = i - base;

      bool used = (map->data[bit / 8] & (1u << (bit % 8))) != 0;

      // Skip allocated entries when looking for free space.
      if (alloc && used) {
        continue;
      }

      // Cannot free an entry that is already free.
      if (!alloc && !used) {
        brelse(map);
        return -EINVAL;
      }

      // Zero a newly allocated data block.
      if (alloc && !inode) {
        struct buf* data = bclear(fs->dev, i);

        if (data == nullptr) {
          brelse(map);
          return -EIO;
        }

        int err = bwrite(data);
        brelse(data);

        if (err != 0) {
          brelse(map);
          return -EIO;
        }
      }

      // Update the bitmap and superblock.
      int err = update_bit(fs, map, bit, count, alloc);

      brelse(map);

      // Return the newly allocated block or inode number.
      if (err == 0 && alloc) {
        *number = i;
      }

      return err;
    }

    brelse(map);
  }

  return -ENOSPC;
}

// Allocate a free data block.
int myfs_alloc_block(struct fs_mount* fs, uint32* block) {
  return change_bitmap(fs, false, true, block);
}

// Free a previously allocated data block.
int myfs_free_block(struct fs_mount* fs, uint32 block) {
  return change_bitmap(fs, false, false, &block);
}

// Allocate a free inode.
int myfs_alloc_inode(struct fs_mount* fs, uint32* ino) {
  return change_bitmap(fs, true, true, ino);
}

// Free a previously allocated inode.
int myfs_free_inode(struct fs_mount* fs, uint32 ino) {
  return change_bitmap(fs, true, false, &ino);
}