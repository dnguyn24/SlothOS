#include "syscall.h"

#include "compositor.h"
#include "console.h"
#include "context.h"
#include "debug.h"
#include "drivers/uart.h"
#include "elf.h"
#include "fs/fs_selftest.h"
#include "fs/myfs.h"
#include "fs/path.h"
#include "printf.h"
#include "proc.h"
#include "scheduling.h"
#include "uaccess.h"
#include "userprogs.h"
#include "utils.h"
#include "vm/mmu_regs.h"
#include "vm/mmu_switch.h"

static int64 sys_yield(context_t* ctx) {
  ctx->x[0] = 0;
  DEBUG(printf("pid %d (%s) yields\r\n", current_process->pid,
               current_process->name));
  yield();
}
static int64 sys_ticks(context_t* ctx) {
  (void)ctx;
  uint64 count;
  __asm__ volatile(
      "isb\n"
      "mrs %0, CNTPCT_EL0"
      : "=r"(count));

  uint64 frequency;

  __asm__ volatile("mrs %0, CNTFRQ_EL0" : "=r"(frequency));

  uint64 ticks = count * 1000 / frequency;
  return ticks;
}

static int64 sys_getpid(context_t* ctx) {
  (void)ctx;
  return current_process->pid;
}

static int64 sys_write(context_t* ctx) {
  int fd = (int)ctx->x[0];
  const void* buf = (const void*)ctx->x[1];
  size_t n = (size_t)ctx->x[2];

  struct file* file = file_lookup(fd);

  if (file != nullptr && file->type == FILE_VNODE) {
    // Check permissions and user memory.
    if (!(file->flags & (O_WRONLY | O_RDWR)) || !user_range_ok(buf, n, false)) {
      return -1;
    }

    uint8 chunk[BLOCK_SIZE];
    uint64 done = 0;

    sleeplock_acquire(&file->lock);
    // Append writes start at the end of the file.
    uint64 pos = (file->flags & O_APPEND) ? file->vnode->size : file->offset;

    while (done < n) {
      uint64 amount = n - done;

      if (amount > sizeof(chunk)) {
        amount = sizeof(chunk);
      }

      // Copy user data into the kernel buffer.
      if (copy_from_user(chunk, (const uint8*)buf + done, amount) != 0) {
        sleeplock_release(&file->lock);
        return -1;
      }

      int64 r = vfs_write(file->vnode, pos, chunk, amount);

      if (r <= 0) {
        sleeplock_release(&file->lock);

        return done == 0 ? r : (int64)done;
      }

      pos += r;
      file->offset = pos;
      done += r;

      // Stop on a partial write.
      if ((uint64)r < amount) {
        break;
      }
    }
    sleeplock_release(&file->lock);

    return done;
  }

  if (file == 0 || file->type != FILE_CONSOLE) {
    return -1;
  }

  if (!user_range_ok(buf, n, false)) {
    return -1;
  }

  char chunk[128];
  uint64 written = 0;
  while (written < n) {
    uint64 amount = n - written;

    if (amount > sizeof(chunk)) {
      amount = sizeof(chunk);
    }

    if (copy_from_user(chunk, (const char*)buf + written, amount) != 0) {
      return -1;
    }

    for (uint64 i = 0; i < amount; i++) {
      uart_send(chunk[i]);
    }
    written += amount;
  }
  return written;
}

static int64 sys_read(context_t* ctx) {
  int fd = (int)ctx->x[0];
  const void* buf = (const void*)ctx->x[1];
  size_t n = (size_t)ctx->x[2];

  struct file* file = file_lookup(fd);

  if (file != nullptr && file->type == FILE_VNODE) {
    // Check permissions and user memory.
    if ((file->flags & O_WRONLY) || !user_range_ok(buf, n, true)) {
      return -1;
    }

    if (file->vnode->type == V_DIR) {
      return -EISDIR;
    }

    uint8 chunk[BLOCK_SIZE];
    uint64 done = 0;

    sleeplock_acquire(&file->lock);
    while (done < n) {
      uint64 amount = n - done;

      if (amount > sizeof(chunk)) {
        amount = sizeof(chunk);
      }

      // Read into the kernel buffer.
      int64 r = vfs_read(file->vnode, file->offset, chunk, amount);

      if (r <= 0) {
        sleeplock_release(&file->lock);

        return done == 0 ? r : (int64)done;
      }

      // Copy into user memory.
      if (copy_to_user((uint8*)buf + done, chunk, r) != 0) {
        sleeplock_release(&file->lock);

        return -1;
      }

      file->offset += r;
      done += r;
    }
    sleeplock_release(&file->lock);

    return done;
  }

  if (file == 0 || file->type != FILE_CONSOLE) {
    return -1;
  }

  if (!user_range_ok(buf, n, true)) {
    return -1;
  }

  if (n == 0) {
    return 0;
  }

  sys_console_focus();
  struct proc* p = current_process;
  while (p->input_buf.count == 0) {
    block(&p->input_buf);
  }

  uint8 chunk[128];
  uint64 copied = 0;
  while (copied < n && p->input_buf.count > 0) {
    uint64 amount = 0;
    while (amount < sizeof(chunk) && amount < n - copied &&
           ringbuf_pop(&p->input_buf, &chunk[amount])) {
      amount++;
    }

    if (copy_to_user((char*)buf + copied, chunk, amount) != 0) {
      return -1;
    }
    copied += amount;
  }
  return copied;
}

int64 sys_peek(context_t* ctx) {
  int fd = (int)ctx->x[0];
  struct file* file = file_lookup(fd);
  if (file == 0 || file->type != FILE_CONSOLE) {
    return -1;
  }

  sys_console_focus();
  return current_process->input_buf.count;
}

static int64 sys_process_info(context_t* ctx) {
  struct pinfo* buf = (struct pinfo*)ctx->x[0];
  int max = (int)ctx->x[1];
  if (max < 0) {
    return -1;
  }
  if (max == 0) {
    return 0;
  }

  uint64 capacity = (uint64)max;

  if (capacity > (uint64)-1 / sizeof(*buf)) {
    return -1;
  }
  if (!user_range_ok(buf, capacity * sizeof(*buf), true)) {
    return -1;
  }

  int count = 0;

  for (int i = 0; i < NPROC && count < max; i++) {
    const struct proc* p = &processes[i];

    if (p->state == UNUSED) {
      continue;
    }

    struct pinfo info = {0};
    info.pid = (uint32)p->pid;
    info.ppid = (uint32)p->parent_pid;
    info.state = (uint32)p->state;

    for (unsigned int j = 0;
         j < sizeof(info.name) - 1 && j < sizeof(p->name) && p->name[j] != '\0';
         j++) {
      info.name[j] = p->name[j];
    }
    if (copy_to_user(&buf[count], &info, sizeof(info)) != 0) {
      return -1;
    }
    count++;
  }
  return count;
}

static int64 sys_init_canvas(context_t* ctx) {
  (void)ctx;

  struct proc* p = current_process;

  if (p->canvas != nullptr) {
    return USER_CANVAS_BASE;
  }

  const struct fb_info* fb = fb_get_info();
  const uint32 border = 2;

  if (!fb->pixels || fb->depth != 32) {
    return 0;
  }

  uint32 cell_width = fb->width / 2;
  uint32 cell_height = fb->height / 2;

  if (cell_width <= 2 * border || cell_height <= 2 * border) {
    return 0;
  }

  int cell = -1;

  for (int candidate = 0; candidate < 4; candidate++) {
    uint32 x = (candidate % 2) * cell_width + border;
    uint32 y = (candidate / 2) * cell_height + border;
    bool occupied = false;

    for (int i = 0; i < NPROC; i++) {
      const struct proc* other = &processes[i];

      if (other->state != UNUSED && other->canvas != 0 &&
          other->window.x == x && other->window.y == y) {
        occupied = true;
        break;
      }
    }

    if (!occupied) {
      cell = candidate;
      break;
    }
  }

  if (cell < 0) {
    return 0;
  }

  uint32 width = cell_width - 2 * border;
  uint32 height = cell_height - 2 * border;

  uint64 row_bytes = (uint64)width * sizeof(uint32);
  if (height > (CANVAS_SIZE - sizeof(struct canvas)) / row_bytes) {
    return 0;
  }

  paddr_t canvas_pa = CANVASES_BASE + (uint64)p->pid * CANVAS_SIZE;
  struct canvas* canvas = (struct canvas*)KERNEL_PHYS_TO_VIRT(canvas_pa);
  uint32* kernel_pixels = (uint32*)(canvas + 1);

  memset(canvas, 0, CANVAS_SIZE);

  uint64 offset = 0;
  for (; offset < CANVAS_SIZE; offset += PAGE_SIZE) {
    if (pagetable_add_mapping(p->pagetable, USER_CANVAS_BASE + offset,
                              canvas_pa + offset, DESC_DATA_PAGE_ATTR) != 0) {
      for (uint64 prev = 0; prev < offset; prev += PAGE_SIZE) {
        *pagetable_walk(p->pagetable, USER_CANVAS_BASE + prev) = 0;
      }
      mmu_switch_pagetable(mmu_ptr_to_pa(p->pagetable));
      return 0;
    }
  }

  *canvas = (struct canvas){
      .pixels = (uint32*)(USER_CANVAS_BASE + sizeof(*canvas)),
      .width = width,
      .height = height,
      .stride = width,
  };

  p->window = (struct window){
      .x = (cell % 2) * cell_width + border,
      .y = (cell / 2) * cell_height + border,
      .width = width,
      .height = height,
  };
  p->canvas = canvas;
  p->canvas_pixels = kernel_pixels;
  p->using_vsync = false;

  mmu_switch_pagetable(mmu_ptr_to_pa(p->pagetable));
  return USER_CANVAS_BASE;
}

static int64 sys_wait_for_vsync(context_t* ctx) {
  (void)ctx;
  if (current_process->canvas == 0) {
    return 0;
  }
  wait_for_vsync();
  return 0;
}

static int64 sys_spawn(context_t* ctx) {
  const char* user_name = (const char*)ctx->x[0];
  int stdin_fd = (int)ctx->x[1];
  int stdout_fd = (int)ctx->x[2];

  char name[PROG_MAXNAME];

  if (copy_str_from_user(name, user_name, sizeof(name)) != 0) {
    return -1;
  }

  struct proginfo* prog = find_program(name);
  if (prog == 0) {
    return -1;
  }

  struct file* input = file_lookup(stdin_fd);
  struct file* output = file_lookup(stdout_fd);

  if (input == 0 || output == 0) {
    return -1;
  }

  struct proc* child = allocproc(name);
  if (child == 0) {
    return -1;
  }

  if (load_elf((struct elf_header*)prog->elf_start, child) != 0) {
    proc_close_file(child);
    child->state = UNUSED;
    return -1;
  }

  proc_close_file(child);
  child->files[0] = input;
  input->ref_count++;

  child->files[1] = output;
  output->ref_count++;

  child->working_dir = current_process->working_dir;
  if (child->working_dir != nullptr) {
    vfs_ref(child->working_dir);
  }
  child->parent_pid = current_process->pid;
  child->exit_status = 0;

  child->state = RUNNABLE;

  return child->pid;
}

static int64 sys_exit(context_t* ctx) {
  proc_exit((int)ctx->x[0]);
}

static int64 sys_wait(context_t* ctx) {
  int pid = (int)ctx->x[0];
  struct proc* parent = current_process;

  if (pid < 0 || pid >= NPROC) {
    return -1;
  }

  struct proc* child = &processes[pid];

  if (child->state == UNUSED || child->parent_pid != parent->pid) {
    return -1;
  }

  while (child->state != ZOMBIE) {
    block(parent);
  }

  int status = child->exit_status;

  child->parent_pid = -1;
  child->state = UNUSED;

  return status;
}

static int64 sys_fs_trace(context_t* ctx) {
  (void)ctx;
  return fs_trace();
}

static int64 sys_close(context_t* ctx) {
  int fd = (int)ctx->x[0];

  struct file* file = file_lookup(fd);
  if (file == nullptr) {
    return -1;
  }

  current_process->files[fd] = nullptr;
  put_file(file);
  return 0;
}

static int64 sys_open(context_t* ctx) {
  const char* src = (const char*)ctx->x[0];
  int flags = (int)ctx->x[1];

  char path[VFS_PATH_MAX];

  if (copy_str_from_user(path, src, sizeof(path)) != 0) {
    return user_range_ok(src, sizeof(path), false) ? -ENAMETOOLONG : -EFAULT;
  }

  int mode = flags & (O_WRONLY | O_RDWR);

  if (mode == (O_WRONLY | O_RDWR) ||
      (flags & ~(O_WRONLY | O_RDWR | O_CREAT | O_TRUNC | O_APPEND))) {
    return -EINVAL;
  }

  // Find the lowest available descriptor.
  int fd = 0;

  while (fd < MAX_NUM_FDS && current_process->files[fd] != nullptr) {
    fd++;
  }

  if (fd == MAX_NUM_FDS) {
    return -EMFILE;
  }

  struct file* file = alloc_file(flags);

  if (file == nullptr) {
    return -ENFILE;
  }

  int err = path_lookup(current_process->working_dir, path, &file->vnode);

  // Create the file if it doesn't exist and O_CREAT is set.
  if (err == -ENOENT && (flags & O_CREAT)) {
    uint32 len = 0;

    while (path[len] != '\0') {
      len++;
    }

    // Cannot create an empty name or file with a trailing slash.
    if (len == 0 || path[len - 1] == '/') {
      goto fail;
    }

    struct vnode* dir;
    char name[VFS_NAME_MAX + 1];

    err = path_parent(current_process->working_dir, path, &dir, name);

    if (err < 0) {
      goto fail;
    }

    err = vfs_create(dir, name, V_FILE, &file->vnode);
    vfs_put(dir);

    if (err == -EEXIST) {
      err = path_lookup(current_process->working_dir, path, &file->vnode);
    }
  }

  if (err < 0) {
    goto fail;
  }

  // Directories can only be opened read-only.
  if (file->vnode->type == V_DIR && flags != O_RDONLY) {
    err = -EISDIR;
    goto fail;
  }

  // Empty the file if requested and writable.
  if ((flags & O_TRUNC) && mode != O_RDONLY) {
    err = vfs_truncate(file->vnode);

    if (err < 0) {
      goto fail;
    }
  }

  current_process->files[fd] = file;

  return fd;

fail:
  put_file(file);
  return err;
}

static int64 sys_lseek(context_t* ctx) {
  struct file* file = file_lookup((int)ctx->x[0]);
  int64 delta = (int64)ctx->x[1];
  int whence = (int)ctx->x[2];

  if (file == nullptr) {
    return -EBADF;
  }

  if (file->type != FILE_VNODE) {
    return -ESPIPE;
  }

  uint64 base;

  sleeplock_acquire(&file->lock);
  switch (whence) {
    case SEEK_SET:
      base = 0;
      break;

    case SEEK_CUR:
      base = file->offset;
      break;

    case SEEK_END:
      base = file->vnode->size;
      break;

    default:
      sleeplock_release(&file->lock);

      return -EINVAL;
  }

  int64 pos;

  // Check for overflow and negative offsets.
  if (__builtin_add_overflow(base, delta, &pos) || pos < 0) {
    sleeplock_release(&file->lock);

    return -EINVAL;
  }

  file->offset = pos;
  sleeplock_release(&file->lock);

  return pos;
}

// Copy a pathname from user memory.
static int copy_path(const char* src, char* path) {
  if (copy_str_from_user(path, src, VFS_PATH_MAX) != 0) {
    return user_range_ok(src, VFS_PATH_MAX, false) ? -ENAMETOOLONG : -EFAULT;
  }

  return 0;
}

static int64 sys_stat(context_t* ctx) {
  char path[VFS_PATH_MAX];

  int err = copy_path((const char*)ctx->x[0], path);

  if (err < 0) {
    return err;
  }

  // Find the vnode.
  struct vnode* v;

  err = path_lookup(current_process->working_dir, path, &v);

  if (err < 0) {
    return err;
  }

  // Get file information and release the vnode.
  struct vfs_stat st;

  vfs_stat(v, &st);
  vfs_put(v);

  // Copy the result to user memory.
  return copy_to_user((void*)ctx->x[1], &st, sizeof(st)) == 0 ? 0 : -EFAULT;
}

static int64 sys_fstat(context_t* ctx) {
  struct file* file = file_lookup((int)ctx->x[0]);

  if (file == nullptr) {
    return -EBADF;
  }

  // Console descriptors have type V_OTHER and zeroed fields.
  struct vfs_stat st = {
      .type = V_OTHER,
  };

  if (file->type == FILE_VNODE) {
    vfs_stat(file->vnode, &st);
  }

  return copy_to_user((void*)ctx->x[1], &st, sizeof(st)) == 0 ? 0 : -EFAULT;
}

static int64 sys_readdir(context_t* ctx) {
  struct file* file = file_lookup((int)ctx->x[0]);

  if (file == nullptr) {
    return -EBADF;
  }

  if (file->type != FILE_VNODE || file->vnode->type != V_DIR) {
    return -ENOTDIR;
  }

  void* dst = (void*)ctx->x[1];
  struct vfs_dirent entry = {0};

  // Validate the user buffer.
  if (!user_range_ok(dst, sizeof(entry), true)) {
    return -EFAULT;
  }
  sleeplock_acquire(&file->lock);

  // Read the next directory entry.
  uint64 next = file->offset;

  int result = vfs_readdir(file->vnode, &next, &entry);

  // End of directory or an error.
  if (result <= 0) {
    sleeplock_release(&file->lock);
    return result;
  }

  if (copy_to_user(dst, &entry, sizeof(entry)) != 0) {
    sleeplock_release(&file->lock);
    return -EFAULT;
  }

  // Update the position after successfully copying the entry.
  file->offset = next;

  sleeplock_release(&file->lock);
  return 1;
}

static int64 sys_mkdir(context_t* ctx) {
  char path[VFS_PATH_MAX];

  int err = copy_path((const char*)ctx->x[0], path);

  if (err < 0) {
    return err;
  }

  // Find the parent directory and last name.
  struct vnode* dir;
  char name[VFS_NAME_MAX + 1];

  err = path_parent(current_process->working_dir, path, &dir, name);

  if (err < 0) {
    // "/", "." and ".." already exist.
    return err == -EINVAL ? -EEXIST : err;
  }

  // Create the directory.
  err = vfs_create(dir, name, V_DIR, nullptr);

  vfs_put(dir);

  return err;
}

static int64 sys_unlink(context_t* ctx) {
  char path[VFS_PATH_MAX];

  int err = copy_path((const char*)ctx->x[0], path);

  if (err < 0) {
    return err;
  }

  // A trailing slash requires a directory.
  uint32 len = 0;

  while (path[len] != '\0') {
    len++;
  }

  if (len > 0 && path[len - 1] == '/') {
    struct vnode* v;

    err = path_lookup(current_process->working_dir, path, &v);

    if (err < 0) {
      return err;
    }

    vfs_put(v);
  }

  // Find the parent directory and last name.
  struct vnode* dir;
  char name[VFS_NAME_MAX + 1];

  err = path_parent(current_process->working_dir, path, &dir, name);

  if (err < 0) {
    return err;
  }

  // Remove the file or empty directory.
  err = vfs_unlink(dir, name);

  vfs_put(dir);

  return err;
}

static int64 sys_chdir(context_t* ctx) {
  char path[VFS_PATH_MAX];

  int err = copy_path((const char*)ctx->x[0], path);

  if (err < 0) {
    return err;
  }

  struct vnode* directory;

  err = path_lookup(current_process->working_dir, path, &directory);
  if (err < 0) {
    return err;
  }

  if (directory->type != V_DIR) {
    vfs_put(directory);
    return -ENOTDIR;
  }

  struct vnode* prev = current_process->working_dir;
  current_process->working_dir = directory;

  if (prev != nullptr) {
    vfs_put(prev);
  }

  return 0;
}

static int cwd_helper(struct vnode* parent, uint64 inode,
                      struct vfs_dirent* entry) {
  uint64 offset = 0;
  while (vfs_readdir(parent, &offset, entry) == 1) {
    if (entry->ino == inode) {
      if (entry->type != V_DIR || entry->namelen == 0 ||
          entry->namelen > VFS_NAME_MAX) {
        return -EIO;
      }

      return 0;
    }
  }

  return -EIO;
}

static int64 sys_getcwd(context_t* ctx) {
  char* buf = (char*)ctx->x[0];
  uint64 size = ctx->x[1];

  struct vnode* cwd = current_process->working_dir;

  // Validate the user buffer.
  if (!user_range_ok(buf, size, true)) {
    return -EFAULT;
  }

  // Even "/" needs two bytes including the null terminator.
  if (size < 2) {
    return -ERANGE;
  }

  if (cwd == nullptr) {
    return -EIO;
  }

  // calculate the path length, then build the path.
  for (int pass = 0; pass < 2; pass++) {
    uint64 used = 1;  // Reserve space for null terminator.

    struct vnode* cur = cwd;
    vfs_ref(cur);

    while (true) {
      struct vnode* child = cur;

      // Check whether reached a filesystem root.
      if (cur->ino == cur->mnt->root_ino) {
        child = cur->mnt->covered;

        // Reached the root of the entire directory tree.
        if (child == nullptr) {
          break;
        }
      }

      uint64 ino = child->ino;

      // Find the parent directory.
      struct vnode* parent;

      int err = vfs_dirlookup(child, "..", &parent);

      vfs_put(cur);

      if (err < 0) {
        return -EIO;
      }

      cur = parent;

      // Find the child's name in its parent.
      struct vfs_dirent d;

      if (cwd_helper(cur, ino, &d) < 0) {
        vfs_put(cur);
        return -EIO;
      }

      // Include the slash before each name.
      used += d.namelen + 1;

      if (used > size) {
        vfs_put(cur);
        return -ERANGE;
      }

      // Build the path backwards during the second pass.
      if (pass == 1) {
        char* dst = buf + (size - used);

        if (copy_to_user(dst, "/", 1) ||
            copy_to_user(dst + 1, d.name, d.namelen)) {
          vfs_put(cur);
          return -EFAULT;
        }
      }
    }

    vfs_put(cur);

    if (used == 1) {
      return copy_to_user(buf, "/", 2) ? -EFAULT : 0;
    }

    if (pass == 1 && used != size) {
      return -EIO;
    }

    size = used;
  }

  // null terminator.
  return copy_to_user(buf + size - 1, "", 1) ? -EFAULT : 0;
}

typedef int64 (*syscall_handler)(context_t*);

static const syscall_handler dispatch_table[] = {
    [SYS_yield] = sys_yield,
    [SYS_ticks] = sys_ticks,
    [SYS_write] = sys_write,
    [SYS_read] = sys_read,
    [SYS_getpid] = sys_getpid,
    [SYS_peek] = sys_peek,
    [SYS_process_info] = sys_process_info,
    [SYS_init_canvas] = sys_init_canvas,
    [SYS_wait_for_vsync] = sys_wait_for_vsync,
    [SYS_spawn] = sys_spawn,
    [SYS_exit] = sys_exit,
    [SYS_wait] = sys_wait,
    [SYS_fs_trace] = sys_fs_trace,
    [SYS_close] = sys_close,
    [SYS_open] = sys_open,
    [SYS_lseek] = sys_lseek,
    [SYS_stat] = sys_stat,
    [SYS_fstat] = sys_fstat,
    [SYS_readdir] = sys_readdir,
    [SYS_mkdir] = sys_mkdir,
    [SYS_unlink] = sys_unlink,
    [SYS_chdir] = sys_chdir,
    [SYS_getcwd] = sys_getcwd};

[[noreturn]] void handle_syscall(context_t* ctx, unsigned int call_num) {
  unsigned int count = sizeof(dispatch_table) / sizeof(dispatch_table[0]);
  current_process->context = ctx;

  if (call_num >= count || dispatch_table[call_num] == 0) {
    ctx->x[0] = (uint64)-1;
  } else {
    ctx->x[0] = dispatch_table[call_num](ctx);
  }
  restore_context(ctx);
}
