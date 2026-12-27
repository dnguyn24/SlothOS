#ifndef _PRINTF_H
#define _PRINTF_H

#include "types.h"

void printf(const char* format, ...);
void vprintf(const char* format, va_list args);

#endif