/* minilib.h —— 示例工程不依赖 newlib 的极简声明（只给 common/src/minilibc.c 用） */
#ifndef MINILIB_H
#define MINILIB_H

#include <stdint.h>
#include <stddef.h>

void *memcpy(void *dst, const void *src, size_t n);
void *memset(void *dst, int c, size_t n);
void *memmove(void *dst, const void *src, size_t n);
int   memcmp(const void *a, const void *b, size_t n);
size_t strlen(const char *s);

#endif
