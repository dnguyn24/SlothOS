#include "u_string.h"

struct format_output {
  char* buffer;
  size_t capacity;
  size_t length;
};

static void append_char(struct format_output* out, char character) {
  if (out->capacity > 0 && out->length < out->capacity - 1) {
    out->buffer[out->length] = character;
  }

  out->length++;
}

static void append_string(struct format_output* out, const char* string) {
  while (*string != '\0') {
    append_char(out, *string++);
  }
}

static void print_unsigned(struct format_output* out, unsigned long value,
                           unsigned base, unsigned width) {
  char digits[] = "0123456789abcdef";
  char buffer[sizeof(unsigned long) * 8];
  unsigned count = 0;

  if (value == 0) {
    buffer[count++] = '0';
  } else {
    while (value != 0) {
      buffer[count++] = digits[value % base];
      value /= base;
    }
  }

  while (count < width) {
    append_char(out, '0');
    width--;
  }

  while (count > 0) {
    append_char(out, buffer[--count]);
  }
}

static void print_signed(struct format_output* out, long value,
                         unsigned width) {
  unsigned long magnitude;

  if (value < 0) {
    append_char(out, '-');
    magnitude = 0UL - (unsigned long)value;
  } else {
    magnitude = (unsigned long)value;
  }

  print_unsigned(out, magnitude, 10, width);
}

static void format_string(struct format_output* out, const char* format,
                          va_list args) {
  if (format == 0) {
    append_string(out, "[sprintf error: null format]\r\n");
    return;
  }

  while (*format != '\0') {
    if (*format != '%') {
      append_char(out, *format++);
      continue;
    }

    format++;

    if (*format == '\0') {
      append_string(out, "[sprintf error: incomplete format]\r\n");
      return;
    }

    if (*format == '%') {
      append_char(out, '%');
      format++;
      continue;
    }

    if (*format == 'l') {
      format++;

      switch (*format) {
        case 'd':
          print_signed(out, va_arg(args, long), 0);
          break;

        case 'u':
          print_unsigned(out, va_arg(args, unsigned long), 10, 0);
          break;

        case 'x':
          print_unsigned(out, va_arg(args, unsigned long), 16,
                         sizeof(unsigned long) * 2);
          break;

        default:
          append_string(out, "[sprintf error: unsupported long format]\r\n");
          return;
      }

      format++;
      continue;
    }

    switch (*format) {
      case 'd':
        print_signed(out, (long)va_arg(args, int), 0);
        break;

      case 'u':
        print_unsigned(out, (unsigned long)va_arg(args, unsigned int), 10, 0);
        break;

      case 'x':
        print_unsigned(out, (unsigned long)va_arg(args, unsigned int), 16,
                       sizeof(unsigned int) * 2);
        break;

      case 'p':
        print_unsigned(out, (unsigned long)va_arg(args, uintptr_t), 16,
                       sizeof(uintptr_t) * 2);
        break;

      case 'c':
        append_char(out, (char)va_arg(args, int));
        break;

      case 's': {
        const char* string = va_arg(args, const char*);

        if (string == 0) {
          append_string(out, "[sprintf error: null string]\r\n");
          return;
        }

        append_string(out, string);
        break;
      }

      default:
        append_string(out, "[sprintf error: unsupported format]\r\n");
        return;
    }

    format++;
  }
}

size_t strlen(const char* string) {
  size_t length = 0;

  while (string[length] != '\0') {
    length++;
  }

  return length;
}

int vsnprintf(char* buffer, size_t capacity, const char* format, va_list args) {
  if (!buffer && capacity != 0) {
    return -1;
  }

  struct format_output out = {
      .buffer = buffer,
      .capacity = capacity,
      .length = 0,
  };

  format_string(&out, format, args);

  if (capacity != 0) {
    size_t end = out.length < capacity ? out.length : capacity - 1;

    buffer[end] = '\0';
  }

  // Return the full formatted length, even if the buffer was too small.
  return out.length <= 0x7FFFFFFFu ? (int)out.length : -1;
}

int snprintf(char* buffer, size_t capacity, const char* format, ...) {
  va_list args;

  va_start(args, format);
  int length = vsnprintf(buffer, capacity, format, args);
  va_end(args);

  return length;
}

int vsprintf(char* buffer, const char* format, va_list args) {
  // Like ordinary sprintf, the caller must provide enough space.
  return vsnprintf(buffer, (size_t)-1, format, args);
}

int sprintf(char* buffer, const char* format, ...) {
  va_list args;

  va_start(args, format);
  int length = vsprintf(buffer, format, args);
  va_end(args);

  return length;
}

int strcmp(const char* left, const char* right) {
  while (*left && *left == *right) {
    left++;
    right++;
  }

  return (unsigned char)*left - (unsigned char)*right;
}

void* memset(void* dest, int value, size_t count) {
  volatile unsigned char* bytes = dest;

  for (size_t i = 0; i < count; i++) {
    bytes[i] = (unsigned char)value;
  }

  return dest;
}