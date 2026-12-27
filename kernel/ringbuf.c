#include "ringbuf.h"

void ringbuf_init(ringbuf_t* buf) {
  buf->head = 0;
  buf->tail = 0;
  buf->count = 0;
  buf->dropped = 0;
}

bool ringbuf_push(ringbuf_t* buf, uint8 byte) {
  if (buf->count == RINGBUF_CAPACITY) {
    buf->dropped++;
    return false;
  }

  buf->data[buf->tail] = byte;
  buf->tail = (buf->tail + 1) % RINGBUF_CAPACITY;
  buf->count++;

  return true;
}

bool ringbuf_pop(ringbuf_t* buf, uint8* out) {
  if (ringbuf_empty(buf)) {
    return false;
  }

  *out = buf->data[buf->head];
  buf->head = (buf->head + 1) % RINGBUF_CAPACITY;
  buf->count--;

  return true;
}

bool ringbuf_empty(const ringbuf_t* buf) {
  return buf->count == 0;
}