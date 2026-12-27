#include "u_common.h"

int main(void) {
  for (;;) {
    printf("keytest: press a key> ");

    int c = getc();

    printf("\r\nkeytest: got '%c', byte value %u\r\n", c, (unsigned int)c);
  }
}