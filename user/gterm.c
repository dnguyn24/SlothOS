#include "lib/u_common.h"
#include "lib/u_string.h"
#include "lib/u_vterm.h"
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

static void write_padded(term_t* term, const char* text, size_t width) {
  term_write(term, text);

  for (size_t i = strlen(text); i < width; i++) {
    term_putc(term, ' ');
  }
}

static void command_ps(term_t* term) {
  struct pinfo info[PROC_INFO_MAX];
  int count = process_info(info, PROC_INFO_MAX);

  if (count < 0) {
    term_write(term, "Unable to read process information\n");
    return;
  }

  write_padded(term, "PID", 5);
  write_padded(term, "PPID", 6);
  write_padded(term, "NAME", 21);
  term_write(term, "STATE\n");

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
    term_printf(term, "%s\n", state_name(info[i].state));
  }
}

static void run_command(term_t* term, char* line) {
  while (*line == ' ' || *line == '\t') {
    line++;
  }

  if (*line == '\0') {
    return;
  }

  // Trim trailing whitespace.
  size_t length = strlen(line);
  while (length > 0 && (line[length - 1] == ' ' || line[length - 1] == '\t')) {
    line[--length] = '\0';
  }

  char* command = line;
  char* args = line;

  while (*args && *args != ' ' && *args != '\t') {
    args++;
  }

  if (*args) {
    *args++ = '\0';

    while (*args == ' ' || *args == '\t') {
      args++;
    }
  }

  if (strcmp(command, "help") == 0) {
    term_write(term,
               "help              List commands\n"
               "clear             Clear the screen\n"
               "echo <text>       Print text\n"
               "ps                Show processes\n"
               "uptime            Show uptime\n"
               "<program>         Run and wait\n"
               "<program> &       Run in background\n"
               "run <program> [&] Run even if name is a built-in\n"
               "wait <pid>        Wait for a child\n");
    return;
  }

  if (strcmp(command, "clear") == 0) {
    term_clear(term);
    return;
  }

  if (strcmp(command, "echo") == 0) {
    term_write(term, args);
    term_putc(term, '\n');
    return;
  }

  if (strcmp(command, "ps") == 0) {
    command_ps(term);
    return;
  }

  if (strcmp(command, "uptime") == 0) {
    term_printf(term, "Uptime: %lu seconds\n", (unsigned long)(ticks() / 1000));
    return;
  }

  if (strcmp(command, "wait") == 0) {
    if (*args == '\0') {
      term_write(term, "Usage: wait <pid>\n");
      return;
    }

    int pid = 0;

    for (const char* s = args; *s; s++) {
      if (*s < '0' || *s > '9') {
        term_write(term, "Usage: wait <pid>\n");
        return;
      }

      int digit = *s - '0';

      if (pid > (2147483647 - digit) / 10) {
        term_write(term, "PID is too large\n");
        return;
      }

      pid = pid * 10 + digit;
    }

    int status = wait(pid);
    term_printf(term, "wait(%d) returned %d\n", pid, status);
    return;
  }

  char* program;
  char* suffix;

  if (strcmp(command, "run") == 0) {
    program = args;

    if (*program == '\0') {
      term_write(term, "Usage: run <program> [&]\n");
      return;
    }

    suffix = program;

    while (*suffix && *suffix != ' ' && *suffix != '\t') {
      suffix++;
    }

    if (*suffix) {
      *suffix++ = '\0';

      while (*suffix == ' ' || *suffix == '\t') {
        suffix++;
      }
    }
  } else {
    program = command;
    suffix = args;
  }

  int background = 0;

  if (*suffix != '\0') {
    if (strcmp(suffix, "&") != 0) {
      term_write(term, "Usage: [run] <program> [&]\n");
      return;
    }

    background = 1;
  }

  int pid = spawn(program, 0, 1);

  if (pid < 0) {
    term_printf(term, "Could not start '%s'\n", program);
    return;
  }

  if (background) {
    term_printf(term, "Started '%s' as pid %d\n", program, pid);
  } else {
    int status = wait(pid);
    term_printf(term, "pid %d exit status: %d\n", pid, status);
  }
}

static void shell_step(term_t* term, shell_t* shell, int input) {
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

    term_putc(term, '\n');
    run_command(term, shell->line);

    shell->length = 0;
    shell->line[0] = '\0';

    term_write(term, PROMPT);
    return;
  }

  // Handle both common backspace codes.
  if (c == 0x08 || c == 0x7F) {
    if (shell->length > 0) {
      shell->length--;
      shell->line[shell->length] = '\0';
      term_backspace(term);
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
    term_putc(term, (char)c);
  }
}

int main(void) {
  struct canvas* canvas = init_canvas();

  if (!canvas || !canvas->pixels) {
    printf("term: nowhere to draw\r\n");
    for (;;) {
      yield();
    }
  }

  term_t terminal;

  if (!term_init(&terminal, canvas, 2, FB_GREEN, FB_BLACK) ||
      terminal.columns < 3) {
    printf("term: canvas too small\r\n");
    for (;;) {
      yield();
    }
  }

  shell_t shell;
  shell.length = 0;
  shell.after_cr = 0;
  shell.line[0] = '\0';
  shell.limit = sizeof(shell.line) - 1;

  // Keep the prompt and editable input within the visible terminal.
  // This lets backspace reach every character even after scrolling.
  size_t cells = (size_t)terminal.columns * terminal.rows;

  if (shell.limit > cells - PROMPT_LENGTH) {
    shell.limit = cells - PROMPT_LENGTH;
  }

  term_write(&terminal, "SlothOS\nType help for commands.\n\n");
  term_write(&terminal, PROMPT);

  for (;;) {
    shell_step(&terminal, &shell, getc());
  }
}