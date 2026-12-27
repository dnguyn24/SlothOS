#include "fs/myfs.h"
#include "utils.h"

// Find the next directory entry.
// The cookie stores the byte offset within the directory.
static int myfs_next_entry(struct vnode* dir, uint64* cookie,
                           struct vfs_dirent* d) {
  struct dir_entry entry;

  while (*cookie < dir->size) {
    if (dir->size - *cookie < sizeof(entry)) {
      return -EIO;
    }

    // Read one directory entry using our existing read function.
    int64 n = myfs_read(dir, *cookie, &entry, sizeof(entry));

    if (n < 0) {
      return (int)n;
    }

    if (n != sizeof(entry)) {
      return -EIO;
    }

    // Move to the next directory entry.
    *cookie += sizeof(entry);

    // Skip deleted entries.
    if (entry.inode == 0) {
      continue;
    }

    // Find the length of the name.
    uint32 len = 0;

    while (len < MAX_NAME_LEN && entry.name[len] != '\0') {
      len++;
    }

    // Fill in the directory entry.
    d->ino = entry.inode;
    d->namelen = len;

    memcpy(d->name, entry.name, len);
    d->name[len] = '\0';

    return 1;
  }

  // No more entries.
  return 0;
}

// Find a name in a directory and return its inode number.
int myfs_lookup(struct vnode* dir, const char* name, uint64* ino) {
  uint64 cookie = 0;
  struct vfs_dirent d;
  int result;

  // "." and ".." are stored like other directory entries.
  while ((result = myfs_next_entry(dir, &cookie, &d)) == 1) {
    if (strcmp(d.name, name) == 0) {
      *ino = d.ino;
      return 0;
    }
  }

  return result < 0 ? result : -ENOENT;
}

// Return one directory entry at a time.
int myfs_readdir(struct vnode* dir, uint64* cookie, struct vfs_dirent* d) {
  uint64 next = *cookie;

  int result = myfs_next_entry(dir, &next, d);

  if (result <= 0) {
    return result;
  }

  // Read the inode to determine whether this is a file or directory.
  struct vnode child = {
      .mnt = dir->mnt,
      .ino = d->ino,
  };

  int err = myfs_read_vnode(&child);

  if (err != 0) {
    return err;
  }

  d->type = child.type;
  *cookie = next;

  return 1;
}

// Reuse the first deleted slot or append a new entry.
static int myfs_add_entry(struct vnode* dir, const struct dir_entry* entry,
                          bool is_dir) {
  struct fs_mount* fs = dir->mnt->fs;
  struct fs_vnode* fv = vnode_private(dir, struct fs_vnode);

  struct dir_entry slot = {0};
  uint64 old_size = dir->size;
  uint64 off = 0;

  // Find an unused directory entry.
  while (off < old_size) {
    int64 n = myfs_read(dir, off, &slot, sizeof(slot));

    if (n != sizeof(slot)) {
      return n < 0 ? (int)n : -EIO;
    }

    if (slot.inode == 0) {
      break;
    }

    off += sizeof(slot);
  }

  // A new subdirectory's .. references its parent.
  if (is_dir) {
    dir->nlink++;
  }

  // Write into the unused slot or grow the directory.
  int64 n = myfs_write(dir, off, entry, sizeof(*entry));

  int err = n == sizeof(*entry) ? 0 : (n < 0 ? (int)n : -EIO);

  // Appending already saves the parent inode.
  // Reusing an existing slot does not change its size.
  if (err == 0 && is_dir && off < old_size) {
    err = myfs_write_vnode(dir);
  }

  if (err == 0) {
    return 0;
  }

  // Undo changes if adding the entry failed.
  if (is_dir) {
    dir->nlink--;
  }

  if (off < old_size) {
    // Restore the previous directory entry.
    if (myfs_write(dir, off, &slot, sizeof(slot)) != sizeof(slot)) {
      return -EIO;
    }
  } else if (dir->size > old_size) {
    // Restore the original directory size.
    dir->size = old_size;

    if (myfs_release_tail(fs, &fv->inode, old_size) != 0) {
      return -EIO;
    }
  }

  fv->inode.size = old_size;
  fv->inode.link_num = dir->nlink;

  return err;
}

int myfs_create(struct vnode* dir, const char* name, enum vtype type,
                uint64* ino) {
  struct fs_mount* fs = dir->mnt->fs;

  struct dir_entry entry = {0};

  // Check the filename length and copy the name.
  for (uint32 i = 0; name[i] != '\0'; i++) {
    if (i >= MAX_NAME_LEN) {
      return -ENAMETOOLONG;
    }

    entry.name[i] = name[i];
  }

  // Allocate a new inode.
  uint32 number;

  int err = myfs_alloc_inode(fs, &number);

  if (err != 0) {
    return err;
  }

  entry.inode = number;

  // Initialize the new vnode.
  // All unspecified fields, including block pointers, start at zero.
  struct vnode child = {
      .mnt = dir->mnt,
      .ino = number,
      .type = type,
      .nlink = type == V_DIR ? 2 : 1,
  };

  if (type == V_DIR) {
    // Initialize the directory with . and ..
    struct dir_entry dots[2] = {
        {.inode = number, .name = "."},
        {.inode = dir->ino, .name = ".."},
    };

    // myfs_write allocates the directory block and saves the inode.
    int64 n = myfs_write(&child, 0, dots, sizeof(dots));

    if (n != sizeof(dots)) {
      err = n < 0 ? (int)n : -EIO;
    }

  } else {
    // An empty regular file needs no data blocks.
    err = myfs_write_vnode(&child);
  }

  // Add the new entry to its parent directory.
  if (err == 0) {
    err = myfs_add_entry(dir, &entry, type == V_DIR);
  }

  // Release allocated resources if creation failed.
  if (err != 0) {
    if (child.size != 0 && myfs_truncate(&child) != 0) {
      return -EIO;
    }

    return myfs_free_inode(fs, number) == 0 ? err : -EIO;
  }

  // Return the newly allocated inode number.
  *ino = number;

  return 0;
}

// Remove the named entry and free unused trailing directory blocks.
static int myfs_remove_entry(struct vnode* dir, const char* name,
                             struct vnode* v) {
  struct fs_mount* fs = dir->mnt->fs;
  struct fs_vnode* fv = vnode_private(dir, struct fs_vnode);

  struct vfs_dirent d;

  uint64 cookie = 0;
  uint64 off = dir->size;
  uint64 end = 0;

  int r;

  // Find the entry being removed and the end of the
  // last remaining occupied entry.
  while ((r = myfs_next_entry(dir, &cookie, &d)) == 1) {
    if (d.ino == v->ino && strcmp(d.name, name) == 0) {
      off = cookie - sizeof(struct dir_entry);
    } else {
      end = cookie;
    }
  }

  if (r < 0) {
    return r;
  }

  if (off == dir->size) {
    return -ENOENT;
  }

  // Clear the directory entry.
  // An inode number of zero indicates a deleted entry.
  struct dir_entry empty = {0};

  int64 n = myfs_write(dir, off, &empty, sizeof(empty));

  if (n != sizeof(empty)) {
    return n < 0 ? (int)n : -EIO;
  }

  // Shrink the directory if its trailing entries are unused.
  if (end < dir->size) {
    int err = myfs_release_tail(fs, &fv->inode, end);

    if (err != 0) {
      return err;
    }

    dir->size = end;
  }

  // Removing a subdirectory removes its .. reference.
  if (v->type == V_DIR) {
    dir->nlink--;
  }

  // Save the updated parent inode.
  return myfs_write_vnode(dir);
}

int myfs_unlink(struct vnode* dir, const char* name, struct vnode* v) {
  struct fs_mount* fs = dir->mnt->fs;

  // A directory must contain only . and ..
  if (v->type == V_DIR) {
    uint64 cookie = 0;
    struct vfs_dirent d;

    int r;

    while ((r = myfs_next_entry(v, &cookie, &d)) == 1) {
      if (strcmp(d.name, ".") != 0 && strcmp(d.name, "..") != 0) {
        return -ENOTEMPTY;
      }
    }

    if (r < 0) {
      return r;
    }
  }

  // Remove the entry from its parent directory.
  int err = myfs_remove_entry(dir, name, v);

  if (err != 0) {
    return err;
  }

  // Our filesystem does not support hard links.
  // The removed file or empty directory has no remaining links.
  v->nlink = 0;

  // Free all direct and indirect blocks.
  err = myfs_truncate(v);

  if (err != 0) {
    return err;
  }

  // Release the inode number.
  return myfs_free_inode(fs, v->ino);
}