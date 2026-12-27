#include "u_common.h"

#include "u_string.h"
#include "u_types.h"

void printf(const char* fmt, ...) {
  char buffer[512];

  va_list args;
  va_start(args, fmt);
  int length = vsnprintf(buffer, sizeof(buffer), fmt, args);
  va_end(args);

  if (length < 0) {
    return;
  }

  size_t n = (size_t)length;
  if (n >= sizeof(buffer)) {
    n = sizeof(buffer) - 1;
  }

  (void)write(1, buffer, n);
}

int getc(void) {
  uint8 c;

  if (read(0, &c, 1) != 1) {
    return -1;
  }

  return c;
}

int hasc(void) {
  return peek(0);
}
