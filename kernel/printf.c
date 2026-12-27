#include "printf.h"

#include "drivers/uart.h"
#include "interrupts.h"

static void print_unsigned(unsigned long value, unsigned base, unsigned width) {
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
    uart_send('0');
    width--;
  }

  while (count > 0) {
    uart_send(buffer[--count]);
  }
}

static void print_signed(long value, unsigned width) {
  unsigned long magnitude;

  if (value < 0) {
    uart_send('-');
    magnitude = 0UL - (unsigned long)value;
  } else {
    magnitude = (unsigned long)value;
  }

  print_unsigned(magnitude, 10, width);
}

void vprintf_temp(const char* format, va_list args) {
  if (format == 0) {
    uart_send_string("[printf error: null format]\r\n");
    return;
  }

  while (*format != '\0') {
    if (*format != '%') {
      uart_send(*format++);
      continue;
    }

    format++;

    if (*format == '\0') {
      uart_send_string("[printf error: incomplete format]\r\n");
      return;
    }

    if (*format == '%') {
      uart_send('%');
      format++;
      continue;
    }

    if (*format == 'l') {
      format++;

      switch (*format) {
        case 'd':
          print_signed(va_arg(args, long), 0);
          break;
        case 'u':
          print_unsigned(va_arg(args, unsigned long), 10, 0);
          break;
        case 'x':
          print_unsigned(va_arg(args, unsigned long), 16,
                         sizeof(unsigned long) * 2);
          break;
        default:
          uart_send_string("[printf error: unsupported long format]\r\n");
          return;
      }

      format++;
      continue;
    }

    switch (*format) {
      case 'd':
        print_signed((long)va_arg(args, int), 0);
        break;
      case 'u':
        print_unsigned((unsigned long)va_arg(args, unsigned int), 10, 0);
        break;
      case 'x':
        print_unsigned((unsigned long)va_arg(args, unsigned int), 16,
                       sizeof(unsigned int) * 2);
        break;
      case 'p':
        print_unsigned((unsigned long)va_arg(args, uintptr_t), 16,
                       sizeof(uintptr_t) * 2);
        break;
      case 'c':
        uart_send((char)va_arg(args, int));
        break;
      case 's': {
        const char* string = va_arg(args, const char*);

        if (string == 0) {
          uart_send_string("[printf error: null string]\r\n");
          return;
        }

        uart_send_string(string);
        break;
      }
      default:
        uart_send_string("[printf error: unsupported format]\r\n");
        return;
    }

    format++;
  }
}

void vprintf(const char* format, va_list args) {
  unsigned long flags = disable_interrupts();
  vprintf_temp(format, args);
  restore_interrupts(flags);
}

void printf(const char* format, ...) {
  va_list args;

  va_start(args, format);
  vprintf(format, args);
  va_end(args);
}