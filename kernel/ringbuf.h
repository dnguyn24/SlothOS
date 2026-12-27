#ifndef RINGBUF_H
#define RINGBUF_H

#include "types.h"

#define RINGBUF_CAPACITY 512

typedef struct {
  uint8 data[RINGBUF_CAPACITY];
  uint32 head;     // Where to read the next byte.
  uint32 tail;     // Where to write the next byte.
  uint32 count;    // Number of bytes currently stored.
  uint64 dropped;  // Number rejected because the buffer was full.
} ringbuf_t;

void ringbuf_init(ringbuf_t* buf);
bool ringbuf_push(ringbuf_t* buf, uint8 byte);
bool ringbuf_pop(ringbuf_t* buf, uint8* out);
bool ringbuf_empty(const ringbuf_t* buf);

#endif