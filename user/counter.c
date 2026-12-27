#include "u_common.h"

/* counter.c - count upwards forever, giving up the CPU after each number.
 *
 * Like hello.c, this program is cooperative. It is useful alongside hello.c
 * because its output carries state: if the counter ever skips a value, or
 * restarts, or repeats one, then your context switch is losing a register.
 */

int main(void) {
  unsigned int ctr = 0;

  for (;;) {
    printf("Process counter: %d\r\n", ctr++);
    yield();
  }

  return 0;
}
