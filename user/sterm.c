#include "lib/u_common.h"
#include "lib/u_fs.h"
#include "lib/u_sterm.h"
#include "lib/u_string.h"
#include "u_syscalls.h"
#include "u_types.h"

#define LINE_CAPACITY 256
#define PROMPT "> "
#define PROMPT_LENGTH 2

typedef struct {
  char line[LINE_CAPACITY];
  size_t length;
  size_t limit;
  int after_cr;
} shell_t;

static const char* state_name(unsigned int state) {
  switch (state) {
    case PROC_INFO_USED:
      return "USED";
    case PROC_INFO_RUNNABLE:
      return "RUNNABLE";
    case PROC_INFO_RUNNING:
      return "RUNNING";
    case PROC_INFO_BLOCKED:
      return "BLOCKED";
    case PROC_INFO_ZOMBIE:
      return "ZOMBIE";
    default:
      return "UNKNOWN";
  }
}

static void write_padded(struct sterm* term, const char* text, size_t width) {
  sterm_puts(term, text);

  for (size_t i = strlen(text); i < width; i++) {
    sterm_putc(term, ' ');
  }
}

static void command_ps(struct sterm* term) {
  struct pinfo info[PROC_INFO_MAX];
  int count = process_info(info, PROC_INFO_MAX);

  if (count < 0) {
    sterm_puts(term, "Unable to read process information\n");
    return;
  }

  write_padded(term, "PID", 5);
  write_padded(term, "PPID", 6);
  write_padded(term, "NAME", 21);
  sterm_puts(term, "STATE\n");

  for (int i = 0; i < count; i++) {
    char number[16];

    snprintf(number, sizeof(number), "%u", info[i].pid);
    write_padded(term, number, 5);

    if (info[i].ppid == (uint32)-1) {
      write_padded(term, "-", 6);
    } else {
      snprintf(number, sizeof(number), "%u", info[i].ppid);
      write_padded(term, number, 6);
    }

    write_padded(term, info[i].name, 21);
    sterm_printf(term, "%s\n", state_name(info[i].state));
  }
}

// Remove leading and trailing whitespace.
static char* trim(char* s) {
  while (*s == ' ' || *s == '\t') {
    s++;
  }

  size_t n = strlen(s);

  while (n && (s[n - 1] == ' ' || s[n - 1] == '\t')) {
    s[--n] = '\0';
  }

  return s;
}

// Show the current working directory.
static void prompt(struct sterm* term) {
  char cwd[PATH_MAX];

  sterm_puts(term, getcwd(cwd, sizeof(cwd)) == 0 ? cwd : "?");
  sterm_puts(term, PROMPT);
}

// List a directory or file.
static int command_ls(struct sterm* out, const char* path) {
  // Default to the working directory.
  if (!*path) {
    path = ".";
  }

  struct stat st;
  int err = stat(path, &st);

  if (err < 0) {
    return err;
  }

  // If it is a regular file, print its name.
  if (st.type != T_DIR) {
    sterm_puts(out, path);
    sterm_putc(out, '\n');
    return 0;
  }

  int fd = open(path, O_RDONLY);

  if (fd < 0) {
    return fd;
  }

  // Print each directory entry.
  struct dirent d;

  while ((err = readdir(fd, &d)) == 1) {
    sterm_puts(out, d.name);
    sterm_putc(out, '\n');
  }

  close(fd);

  return err;
}

// Print file contents or redirected input.
static int command_cat(struct sterm* out, int input, const char* path) {
  if (!*path && input == 0) {
    return -EINVAL;
  }

  int fd = *path ? open(path, O_RDONLY) : input;

  if (fd < 0) {
    return fd;
  }

  struct stat src;
  struct stat dst;

  int err = fstat(fd, &src);

  if (err == 0) {
    err = fstat(out->fd, &dst);
  }

  if (err == 0 && src.type == T_DIR) {
    err = -EISDIR;
  }

  char buf[LINE_CAPACITY];
  uint64 left = err == 0 ? src.size : 0;

  while (left > 0) {
    int64 n = read(fd, buf, left < sizeof(buf) ? left : sizeof(buf));

    if (n <= 0) {
      err = (int)n;
      break;
    }

    // Preserve the original bytes when writing to a file.
    if (dst.type == T_FILE) {
      int64 written = write(out->fd, buf, n);

      if (written != n) {
        err = written < 0 ? (int)written : -ENOSPC;
        break;
      }
    } else {
      for (int64 i = 0; i < n; i++) {
        sterm_putc(out, buf[i]);
      }
    }

    left -= n;
  }

  // Close the file if cat opened it.
  if (*path) {
    close(fd);
  }

  return err;
}

static void run_command(struct sterm* term, char* line) {
  line = trim(line);

  if (!*line) {
    return;
  }

  // Check for background execution.
  size_t len = strlen(line);
  bool background = line[len - 1] == '&';

  if (background) {
    line[len - 1] = '\0';
  }

  // Parse input and output redirection.
  char* input_path = nullptr;
  char* output_path = nullptr;

  int flags = O_WRONLY | O_CREAT;

  char* part = line;
  char op = 0;

  while (true) {
    char* end = part;

    while (*end && *end != '<' && *end != '>') {
      end++;
    }

    char next = *end;
    *end = '\0';

    part = trim(part);

    if (!*part) {
      goto syntax;
    }

    if (op == '<') {
      if (input_path) {
        goto syntax;
      }

      input_path = part;

    } else if (op == '>') {
      if (output_path) {
        goto syntax;
      }

      output_path = part;
    }

    if (!next) {
      break;
    }

    op = next;
    part = end + 1;

    // Check for > or >>.
    if (op == '>') {
      if (*part == '>') {
        flags |= O_APPEND;
        part++;
      } else {
        flags |= O_TRUNC;
      }
    }
  }

  // Separate the command and its argument.
  char* cmd = line;
  char* arg = line;

  while (*arg && *arg != ' ' && *arg != '\t') {
    arg++;
  }

  if (*arg) {
    *arg++ = '\0';
  }

  arg = trim(arg);

  // Default input and output descriptors.
  int input = 0;
  struct sterm out = *term;

  // Input redirection.
  if (input_path) {
    input = open(input_path, O_RDONLY);

    if (input < 0) {
      sterm_printf(term, "%s: %s\n", input_path, strerror(input));
      return;
    }
  }

  // Output redirection.
  if (output_path) {
    out.fd = open(output_path, flags);

    if (out.fd < 0) {
      if (input_path) {
        close(input);
      }

      sterm_printf(term, "%s: %s\n", output_path, strerror(out.fd));
      return;
    }
  }

  int err = 0;
  int pid = -1;

  // Filesystem commands.
  if (strcmp(cmd, "ls") == 0) {
    err = command_ls(&out, arg);

  } else if (strcmp(cmd, "cd") == 0) {
    err = chdir(*arg ? arg : "/");

  } else if (strcmp(cmd, "pwd") == 0) {
    char cwd[PATH_MAX];

    err = getcwd(cwd, sizeof(cwd));

    if (err == 0) {
      sterm_puts(&out, cwd);
      sterm_putc(&out, '\n');
    }

  } else if (strcmp(cmd, "cat") == 0) {
    err = command_cat(&out, input, arg);

  } else if (strcmp(cmd, "mkdir") == 0) {
    err = *arg ? mkdir(arg) : -EINVAL;

  } else if (strcmp(cmd, "rm") == 0) {
    err = *arg ? unlink(arg) : -EINVAL;

    // Existing shell commands.
  } else if (strcmp(cmd, "echo") == 0) {
    sterm_puts(&out, arg);
    sterm_putc(&out, '\n');

  } else if (strcmp(cmd, "ps") == 0) {
    command_ps(&out);

  } else if (strcmp(cmd, "clear") == 0) {
    sterm_clear(&out);

  } else if (strcmp(cmd, "uptime") == 0) {
    sterm_printf(&out, "Uptime: %lu seconds\n",
                 (unsigned long)(ticks() / 1000));

  } else if (strcmp(cmd, "help") == 0) {
    sterm_puts(&out,
               "ls [path], cd [path], pwd, cat [file], mkdir path, rm path\n"
               "help, clear, echo text, ps, uptime, wait pid\n"
               "[run] program [< file] [> file or >> file] [&]\n");

  } else if (strcmp(cmd, "wait") == 0) {
    int id = 0;

    if (!*arg) {
      err = -EINVAL;
    }

    for (char* p = arg; *p; p++) {
      int digit = *p - '0';

      if (digit < 0 || digit > 9 || id > (2147483647 - digit) / 10) {
        err = -EINVAL;
        break;
      }

      id = id * 10 + digit;
    }

    if (!err) {
      sterm_printf(&out, "wait(%d) returned %d\n", id, wait(id));
    }

  } else {
    // Start an external program with its input and output.
    const char* program = strcmp(cmd, "run") == 0 ? arg : cmd;

    if (!*program || (program == cmd && *arg)) {
      err = -EINVAL;
    } else {
      pid = spawn(program, input, out.fd);

      if (pid < 0) {
        sterm_printf(term, "Could not start '%s'\n", program);
      }
    }
  }

  // Release the shell's redirected descriptors.
  if (input_path) {
    close(input);
  }

  if (output_path) {
    close(out.fd);
  }

  // Report errors on the console.
  if (err < 0) {
    sterm_printf(term, "%s: %s\n", cmd, strerror(err));
  }

  // Wait for foreground programs.
  if (pid >= 0) {
    if (background) {
      sterm_printf(term, "Started pid %d\n", pid);
    } else {
      sterm_printf(term, "pid %d exit status: %d\n", pid, wait(pid));
    }
  }

  return;

syntax:
  sterm_puts(term, "Invalid redirection\n");
}

static void shell_step(struct sterm* term, shell_t* shell, int input) {
  if (input < 0) {
    return;
  }

  unsigned char c = (unsigned char)input;

  // Accept CR, LF, or CRLF as Enter.
  // For CRLF, ignore the LF after processing the CR.
  if (c == '\n' && shell->after_cr) {
    shell->after_cr = 0;
    return;
  }

  shell->after_cr = (c == '\r');

  if (c == '\r' || c == '\n') {
    shell->line[shell->length] = '\0';

    sterm_putc(term, '\n');
    run_command(term, shell->line);

    shell->length = 0;
    shell->line[0] = '\0';

    prompt(term);
    return;
  }

  // Handle both common backspace codes.
  if (c == 0x08 || c == 0x7F) {
    if (shell->length > 0) {
      shell->length--;
      shell->line[shell->length] = '\0';
      sterm_puts(term, "\b \b");
    }

    return;
  }

  // Treat a typed tab as one space.
  if (c == '\t') {
    c = ' ';
  }

  // Accept printable ASCII while space remains in the input buffer.
  if (c >= 32 && c <= 126 && shell->length < shell->limit) {
    shell->line[shell->length++] = (char)c;
    shell->line[shell->length] = '\0';

    // Echo accepted characters to the terminal.
    sterm_putc(term, (char)c);
  }
}

int main(void) {
  struct sterm terminal;
  sterm_init(&terminal);

  shell_t shell = {0};
  shell.limit = sizeof(shell.line) - 1;

  sterm_puts(&terminal, "SlothOS\nType help for commands.\n\n");
  prompt(&terminal);

  for (;;) {
    shell_step(&terminal, &shell, getc());
  }
}