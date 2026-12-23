#ifndef _STDIO_H
#define _STDIO_H

#include <stdarg.h>
#include <stddef.h>

typedef struct { int std; } FILE;       // only the three std streams for now
extern FILE __std[3];
#define stdin  (&__std[0])
#define stdout (&__std[1])
#define stderr (&__std[2])
#define EOF    (-1)

int   printf(const char* fmt, ...) __attribute__((format(printf, 1, 2)));
int   fprintf(FILE* f, const char* fmt, ...) __attribute__((format(printf, 2, 3)));
int   vfprintf(FILE* f, const char* fmt, va_list ap);
int   snprintf(char* buf, size_t cap, const char* fmt, ...) __attribute__((format(printf, 3, 4)));
int   vsnprintf(char* buf, size_t cap, const char* fmt, va_list ap);
int   fputs(const char* s, FILE* f);
int   puts(const char* s);
int   putchar(int c);
int   getchar(void);
char* fgets(char* s, int n, FILE* f);

#endif
