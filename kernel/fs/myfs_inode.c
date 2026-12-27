#include "fs/myfs.h"
#include "utils.h"

_Static_assert(sizeof(struct fs_vnode) <= VNODE_PRIVATE_SIZE,
               "fs_vnode exceeds vnode private storage");

// Read an inode from disk and populate the vnode.
int myfs_read_vnode(struct vnode* v) {
  struct fs_mount* fs = v->mnt->fs;
  struct fs_vnode* fv = vnode_private(v, struct fs_vnode);

  if (v->ino == 0 || v->ino >= fs->sb->inode_count) {
    return -EIO;
  }

  // Find the block and offset containing the inode.
  uint64 block = fs->sb->inode_start + v->ino / INODES_PER_BLOCK;
  uint64 offset = (v->ino % INODES_PER_BLOCK) * sizeof(struct inode);

  struct buf* b = bread(fs->dev, block);

  if (b == nullptr) {
    return -EIO;
  }

  // Copy the on-disk inode into the vnode's private storage.
  memcpy(&fv->inode, b->data + offset, sizeof(fv->inode));
  brelse(b);

  if (fv->inode.type != V_FILE && fv->inode.type != V_DIR) {
    return -EIO;
  }

  // Fill in the VFS vnode fields.
  v->type = fv->inode.type;
  v->size = fv->inode.size;
  v->nlink = fv->inode.link_num;

  return 0;
}

// Map a file block number to a disk block number.
// Allocate missing blocks when alloc is true.
static int myfs_map(void* ctx, uint64 n, bool alloc, uint64* block) {
  struct vnode* v = ctx;
  struct fs_mount* fs = v->mnt->fs;
  struct fs_vnode* fv = vnode_private(v, struct fs_vnode);
  struct inode* ip = &fv->inode;

  // Check the maximum number of file blocks.
  if (n >= NUM_DIRECT + NUM_INDIRECT) {
    return -EFBIG;
  }

  uint32 data;

  if (n < NUM_DIRECT) {
    // Allocate a direct block if needed.
    if (ip->blocks[n] == 0 && alloc) {
      int err = myfs_alloc_block(fs, &ip->blocks[n]);

      if (err != 0) {
        return err;
      }
    }

    data = ip->blocks[n];

  } else {
    // Allocate the indirect block if needed.
    if (ip->indirect == 0 && alloc) {
      // Need one indirect block and one data block.
      if (fs->sb->free_blocks < 2) {
        return -ENOSPC;
      }

      // myfs_alloc_block already zeroes newly allocated blocks.
      int err = myfs_alloc_block(fs, &ip->indirect);

      if (err != 0) {
        return err;
      }
    }

    // Validate the indirect block.
    if (ip->indirect < fs->sb->data_start ||
        ip->indirect >= fs->sb->block_count) {
      return -EIO;
    }

    struct buf* b = bread(fs->dev, ip->indirect);

    if (b == nullptr) {
      return -EIO;
    }

    // Find the pointer inside the indirect block.
    uint64 offset = (n - NUM_DIRECT) * sizeof(uint32);

    memcpy(&data, b->data + offset, sizeof(data));

    // Allocate the data block if needed.
    if (data == 0 && alloc) {
      int err = myfs_alloc_block(fs, &data);

      if (err != 0) {
        brelse(b);
        return err;
      }

      // Save the new pointer in the indirect block.
      memcpy(b->data + offset, &data, sizeof(data));

      if (bwrite(b) != 0) {
        memset(b->data + offset, 0, sizeof(data));
        brelse(b);
        myfs_free_block(fs, data);
        return -EIO;
      }
    }

    brelse(b);
  }

  // Validate the resulting data block.
  if (data < fs->sb->data_start || data >= fs->sb->block_count) {
    return -EIO;
  }

  *block = data;

  return 0;
}

// Free blocks beyond the specified file size.
int myfs_release_tail(struct fs_mount* fs, struct inode* ip, uint64 size) {
  // Number of data blocks that must remain allocated.
  uint64 keep = (size + BLOCK_SIZE - 1) / BLOCK_SIZE;

  // Free indirect data blocks.
  if (ip->indirect != 0) {
    if (ip->indirect < fs->sb->data_start ||
        ip->indirect >= fs->sb->block_count) {
      return -EIO;
    }

    struct buf* b = bread(fs->dev, ip->indirect);

    if (b == nullptr) {
      return -EIO;
    }

    uint64 first = keep > NUM_DIRECT ? keep - NUM_DIRECT : 0;

    for (uint64 i = first; i < NUM_INDIRECT; i++) {
      uint32 data;
      uint8* slot = b->data + i * sizeof(data);

      memcpy(&data, slot, sizeof(data));

      if (data == 0) {
        continue;
      }

      // Clear the pointer if the indirect block is still needed.
      if (first != 0) {
        memset(slot, 0, sizeof(data));

        if (bwrite(b) != 0) {
          memcpy(slot, &data, sizeof(data));
          brelse(b);
          return -EIO;
        }
      }

      int err = myfs_free_block(fs, data);

      if (err != 0) {
        brelse(b);
        return err;
      }
    }

    brelse(b);

    // Free the indirect block itself if no longer needed.
    if (first == 0) {
      int err = myfs_free_block(fs, ip->indirect);

      if (err != 0) {
        return err;
      }

      ip->indirect = 0;
    }
  }

  // Free unnecessary direct blocks.
  for (uint64 i = keep; i < NUM_DIRECT; i++) {
    if (ip->blocks[i] != 0) {
      int err = myfs_free_block(fs, ip->blocks[i]);

      if (err != 0) {
        return err;
      }

      ip->blocks[i] = 0;
    }
  }

  return 0;
}

// Read file contents using the provided block layer.
int64 myfs_read(struct vnode* v, uint64 off, void* buf, uint64 n) {
  struct fs_mount* fs = v->mnt->fs;

  return blk_file_read(fs->dev, myfs_map, v, off, buf, n);
}

// Free all file blocks and reset the file size to zero.
int myfs_truncate(struct vnode* v) {
  struct fs_mount* fs = v->mnt->fs;
  struct fs_vnode* fv = vnode_private(v, struct fs_vnode);

  if (v->mnt->readonly) {
    return -EROFS;
  }

  // Save the original inode so we can free its blocks.
  struct inode old = fv->inode;

  // Clear all block pointers.
  memset(fv->inode.blocks, 0, sizeof(fv->inode.blocks));
  fv->inode.indirect = 0;

  // Reset the file size.
  v->size = 0;

  // Save the updated inode before freeing its old blocks.
  int err = myfs_write_vnode(v);

  if (err != 0) {
    fv->inode = old;
    v->size = old.size;
    return err;
  }

  // Free all direct blocks, indirect data blocks,
  // and the indirect block itself.
  return myfs_release_tail(fs, &old, 0);
}

// Write a vnode's inode back to disk.
int myfs_write_vnode(struct vnode* v) {
  struct fs_mount* fs = v->mnt->fs;
  struct fs_vnode* fv = vnode_private(v, struct fs_vnode);

  if (v->mnt->readonly) {
    return -EROFS;
  }

  if (v->ino == 0 || v->ino >= fs->sb->inode_count) {
    return -EIO;
  }

  if (v->size > (NUM_DIRECT + NUM_INDIRECT) * BLOCK_SIZE) {
    return -EFBIG;
  }

  // Find the block and offset containing the inode.
  uint64 block = fs->sb->inode_start + v->ino / INODES_PER_BLOCK;
  uint64 offset = (v->ino % INODES_PER_BLOCK) * sizeof(struct inode);

  struct buf* b = bread(fs->dev, block);

  if (b == nullptr) {
    return -EIO;
  }

  // Save the previous inode in case writing fails.
  struct inode old;
  memcpy(&old, b->data + offset, sizeof(old));

  // Update the inode from the vnode.
  fv->inode.type = v->type;
  fv->inode.link_num = v->nlink;
  fv->inode.size = v->size;

  memcpy(b->data + offset, &fv->inode, sizeof(fv->inode));

  int err = bwrite(b);

  if (err != 0) {
    memcpy(b->data + offset, &old, sizeof(old));
  }

  brelse(b);

  return err == 0 ? 0 : -EIO;
}

// Write file contents using the provided block layer.
int64 myfs_write(struct vnode* v, uint64 off, const void* buf, uint64 n) {
  struct fs_mount* fs = v->mnt->fs;
  struct fs_vnode* fv = vnode_private(v, struct fs_vnode);

  uint64 limit = (NUM_DIRECT + NUM_INDIRECT) * BLOCK_SIZE;

  if (v->mnt->readonly) {
    return -EROFS;
  }

  // Reject writes exceeding the maximum file size.
  if (off > limit || n > limit - off) {
    return -EFBIG;
  }

  // Save the original size and inode in case the write fails.
  uint64 old_size = v->size;
  struct inode old_inode = fv->inode;

  // Write the data, allocating blocks as needed.
  int64 written = blk_file_write(fs->dev, myfs_map, v, off, buf, n);

  uint64 size = v->size;

  // Grow the file only if the write extends it.
  if (written > 0 && off + written > size) {
    size = off + written;
  }

  // Release unnecessary blocks after a failed or partial write.
  if (written < 0 || (uint64)written < n) {
    int err = myfs_release_tail(fs, &fv->inode, size);

    if (err != 0) {
      return err;
    }
  }

  // Update the vnode and persist the inode if the file grew.
  if (size > old_size) {
    v->size = size;

    int err = myfs_write_vnode(v);

    if (err != 0) {
      // Free any blocks allocated beyond the original file size.
      int cleanup = myfs_release_tail(fs, &fv->inode, old_size);

      // Restore the original inode and file size.
      fv->inode = old_inode;
      v->size = old_size;

      if (cleanup != 0) {
        return -EIO;
      }

      // Bytes overwritten within the original file remain valid.
      return off < old_size ? (int64)(old_size - off) : err;
    }
  }

  return written;
}