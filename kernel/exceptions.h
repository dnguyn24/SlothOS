#ifndef EXCEPTIONS_H
#define EXCEPTIONS_H

extern char exception_vector_table[];
void exception_init(void* table_addr);

#endif