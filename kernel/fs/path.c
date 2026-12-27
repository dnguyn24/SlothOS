#include "fs/path.h"

#include "fs/fs_init.h"
#include "utils.h"

void path_init(void) {
  // path_walk already falls back to FAT when myfs is unavailable.
  if (myfs_mnt == nullptr || fat_mnt == nullptr) {
    return;
  }

  // Find the covered directory.
  // The trailing slash requires /fat to be a directory.
  struct vnode* covered;

  if (path_lookup(nullptr, "/fat/", &covered) < 0) {
    return;
  }

  // Connect the mount and covered directory.
  // Keep the reference to prevent vnode eviction.
  fat_mnt->covered = covered;
  covered->mounted_here = fat_mnt;
}

// If name is supplied, stop before looking up the last component.
static int path_walk(struct vnode* start, const char* path, struct vnode** out,
                     char* name) {
  // Check the path length, including the null terminator.
  uint32 len = 0;
  while (len < VFS_PATH_MAX && path[len] != '\0') {
    len++;
  }

  if (len == 0) {
    return -ENOENT;
  }

  if (len == VFS_PATH_MAX) {
    return -ENAMETOOLONG;
  }

  // Skip leading slashes.
  uint32 i = 0;
  while (path[i] == '/') {
    i++;
  }

  // A path consisting entirely of slashes has no last name.
  if (name != nullptr && i == len) {
    return -EINVAL;
  }

  struct vnode* cur;
  int err;

  // Get a reference to the starting directory.
  if (path[0] == '/' || start == nullptr) {
    struct mount* root = myfs_mnt != nullptr ? myfs_mnt : fat_mnt;

    if (root == nullptr) {
      return -ENOENT;
    }

    err = vfs_root(root, &cur);
    if (err < 0) {
      return err;
    }
  } else {
    cur = start;
    vfs_ref(cur);
  }

  // Walk through the path one name at a time.
  while (i < len) {
    if (cur->type != V_DIR) {
      err = -ENOTDIR;
      goto fail;
    }

    char component[VFS_NAME_MAX + 1];
    uint32 n = 0;

    // Copy the next name.
    while (i < len && path[i] != '/') {
      if (n == VFS_NAME_MAX) {
        err = -ENAMETOOLONG;
        goto fail;
      }

      component[n++] = path[i++];
    }

    component[n] = '\0';

    // Skip repeated slashes.
    while (path[i] == '/') {
      i++;
    }

    // For path_parent, return the directory and last name.
    if (name != nullptr && i == len) {
      if (strcmp(component, ".") == 0 || strcmp(component, "..") == 0) {
        err = -EINVAL;
        goto fail;
      }

      memcpy(name, component, n + 1);
      *out = cur;
      return 0;
    }

    // Going up from the root of a mounted filesystem.
    struct vnode* dir = cur;

    if (strcmp(component, "..") == 0 && cur->ino == cur->mnt->root_ino &&
        cur->mnt->covered != nullptr) {
      dir = cur->mnt->covered;
    }

    // Look up the next vnode.
    struct vnode* next;

    err = vfs_dirlookup(dir, component, &next);
    if (err < 0) {
      goto fail;
    }

    // Release the previous vnode.
    vfs_put(cur);
    cur = next;

    // Going down into a mounted filesystem.
    if (cur->mounted_here != nullptr) {
      err = vfs_root(cur->mounted_here, &next);
      if (err < 0) {
        goto fail;
      }

      // Release the temporary reference to the covered directory.
      vfs_put(cur);
      cur = next;
    }
  }

  // A trailing slash requires a directory.
  if (path[len - 1] == '/' && cur->type != V_DIR) {
    err = -ENOTDIR;
    goto fail;
  }

  *out = cur;
  return 0;

fail:
  vfs_put(cur);
  return err;
}

int path_lookup(struct vnode* start, const char* path, struct vnode** out) {
  return path_walk(start, path, out, nullptr);
}

int path_parent(struct vnode* start, const char* path, struct vnode** dir,
                char* name) {
  return path_walk(start, path, dir, name);
}