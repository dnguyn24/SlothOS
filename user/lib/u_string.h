#ifndef U_STRING_H
#define U_STRING_H

#include "u_types.h"

size_t strlen(const char* string);

int sprintf(char* buffer, const char* format, ...);
int vsprintf(char* buffer, const char* format, va_list args);

int snprintf(char* buffer, size_t capacity, const char* format, ...);
int vsnprintf(char* buffer, size_t capacity, const char* format, va_list args);

int strcmp(const char* left, const char* right);
void* memset(void* dest, int value, size_t count);
#endif