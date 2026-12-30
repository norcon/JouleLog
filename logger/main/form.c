#include <string.h>

#include "form.h"

static int hex(char c)
{
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    if (c >= 'A' && c <= 'F') return c - 'A' + 10;
    return -1;
}

bool form_field(const char *body, const char *name, char *out, size_t size)
{
    size_t len = strlen(name);
    const char *p = body;
    while (p && !(strncmp(p, name, len) == 0 && p[len] == '=')) {
        p = strchr(p, '&');
        if (p) p++;
    }
    if (!p) return false;
    size_t n = 0;
    for (p += len + 1; *p && *p != '&'; p++) {
        int c = (unsigned char)*p;
        if (c == '+') {
            c = ' ';
        } else if (c == '%') {
            int hi = hex(p[1]), lo = hi < 0 ? -1 : hex(p[2]);
            if (lo < 0) return false;
            c = hi * 16 + lo;
            p += 2;
        }
        if (c < 0x20 || n + 1 >= size) return false;  // no control characters
        out[n++] = (char)c;
    }
    out[n] = 0;
    return true;
}

void json_escape(char *out, size_t size, const char *in)
{
    size_t n = 0;
    for (; *in && n + 3 <= size; in++) {
        if (*in == '"' || *in == '\\') out[n++] = '\\';
        out[n++] = *in;
    }
    out[n] = 0;
}
