#include "types.h"

int user_range_ok(const void* uaddr, uint64 n, bool write);
int copy_from_user(void* kdst, const void* usrc, uint64 n);
int copy_to_user(void* udst, const void* ksrc, uint64 n);
int copy_str_from_user(char* kdst, const char* usrc, size_t max);
