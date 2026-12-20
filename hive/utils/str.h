#ifndef UTILS_STR_HEADER
#define UTILS_STR_HEADER

#include <stddef.h>
#include <stdint.h>

static inline size_t Str_Len(const char* s) { size_t n = 0; while (s[n]) n++; return n; }

static inline int Str_Cmp(const char* a, const char* b) {
    while (*a && *a == *b) { a++; b++; }
    return (unsigned char) *a - (unsigned char) *b;
}

static inline char Str_Lower(char c) { return (c >= 'A' && c <= 'Z') ? (char)(c + 32) : c; }

static inline int Str_CaseCmp(const char* a, const char* b) {
    while (*a && Str_Lower(*a) == Str_Lower(*b)) { a++; b++; }
    return (unsigned char) Str_Lower(*a) - (unsigned char) Str_Lower(*b);
}

// Copies at most cap-1 characters and always terminates.
static inline void Str_Copy(char* dst, const char* src, size_t cap) {
    size_t i = 0;
    if (cap == 0) return;
    for (; i + 1 < cap && src[i]; i++) dst[i] = src[i];
    dst[i] = 0;
}

// Converts n UTF-16 code units to UTF-8 (surrogate pairs handled), always
// terminates dst and returns the number of bytes written (without the NUL).
size_t Utf16ToUtf8(const uint16_t* src, size_t n, char* dst, size_t cap);

#endif // !UTILS_STR_HEADER
