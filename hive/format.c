#include "gonj.h"

// snprintf subset. Returns the length the full result would have had (like snprintf).

#define PUT(c) do { if (n + 1 < cap) buf[n] = (char)(c); n++; } while (0)

static size_t Pad(char* buf, size_t cap, size_t n, int count, char c) {
    while (count-- > 0) PUT(c);
    return n;
}

int gonj_vsnprintf(char* buf, size_t cap, const char* fmt, va_list ap) {
    size_t n = 0;

    for (; *fmt; fmt++) {
        if (*fmt != '%') { PUT(*fmt); continue; }
        fmt++;

        int left = 0, zero = 0;
        for (;; fmt++) {
            if (*fmt == '-') left = 1;
            else if (*fmt == '0') zero = 1;
            else break;
        }
        int width = 0;
        if (*fmt == '*') {
            width = va_arg(ap, int);
            if (width < 0) { left = 1; width = -width; }
            fmt++;
        } else {
            while (*fmt >= '0' && *fmt <= '9') width = width * 10 + (*fmt++ - '0');
        }
        int prec = -1;
        if (*fmt == '.') {
            fmt++;
            prec = 0;
            if (*fmt == '*') { prec = va_arg(ap, int); fmt++; }
            else while (*fmt >= '0' && *fmt <= '9') prec = prec * 10 + (*fmt++ - '0');
        }
        int lng = 0;
        for (;; fmt++) {
            if (*fmt == 'l') lng++;
            else if (*fmt == 'z' || *fmt == 'j' || *fmt == 't') lng = 2;
            else break;
        }

        char tmp[40];
        const char* body = tmp;
        int len = 0;
        const char* prefix = "";
        int plen = 0;
        char conv = *fmt;

        switch (conv) {
        case 's': {
            body = va_arg(ap, const char*);
            if (!body) body = "(null)";
            while (body[len] && (prec < 0 || len < prec)) len++;
            zero = 0;
            break;
        }
        case 'c':
            tmp[0] = (char) va_arg(ap, int);
            len = 1;
            zero = 0;
            break;
        case 'd': case 'i': case 'u': case 'x': case 'X': case 'p': {
            unsigned long long v;
            int neg = 0;
            unsigned base = 10;
            if (conv == 'p') { v = (unsigned long long)(uintptr_t) va_arg(ap, void*); base = 16; prefix = "0x"; plen = 2; }
            else if (conv == 'd' || conv == 'i') {
                long long sv = lng >= 2 ? va_arg(ap, long long) : lng == 1 ? va_arg(ap, long) : va_arg(ap, int);
                if (sv < 0) { neg = 1; v = 0ULL - (unsigned long long) sv; } else v = (unsigned long long) sv;
                if (neg) { prefix = "-"; plen = 1; }
            } else {
                v = lng >= 2 ? va_arg(ap, unsigned long long) : lng == 1 ? va_arg(ap, unsigned long) : va_arg(ap, unsigned);
                if (conv == 'x' || conv == 'X') base = 16;
            }
            const char* digits = conv == 'X' ? "0123456789ABCDEF" : "0123456789abcdef";
            char rev[24];
            int rn = 0;
            do { rev[rn++] = digits[v % base]; v /= base; } while (v);
            while (rn < prec) rev[rn++] = '0';
            for (int i = 0; i < rn; i++) tmp[i] = rev[rn - 1 - i];
            len = rn;
            if (prec >= 0) zero = 0;
            break;
        }
        case '%':
            tmp[0] = '%';
            len = 1;
            break;
        case 0:
            goto done;
        default:
            tmp[0] = '%'; tmp[1] = conv;
            len = 2;
            break;
        }

        int total = plen + len;
        int padn = width > total ? width - total : 0;
        if (!left && !zero) n = Pad(buf, cap, n, padn, ' ');
        for (int i = 0; i < plen; i++) PUT(prefix[i]);
        if (!left && zero) n = Pad(buf, cap, n, padn, '0');
        for (int i = 0; i < len; i++) PUT(body[i]);
        if (left) n = Pad(buf, cap, n, padn, ' ');
    }
done:
    if (cap) buf[n < cap ? n : cap - 1] = 0;
    return (int) n;
}

int gonj_snprintf(char* buf, size_t cap, const char* fmt, ...) {
    va_list ap;
    va_start(ap, fmt);
    int r = gonj_vsnprintf(buf, cap, fmt, ap);
    va_end(ap);
    return r;
}
